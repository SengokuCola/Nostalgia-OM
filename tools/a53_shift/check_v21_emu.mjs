import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const dir = process.argv[2] || '/tmp/is-s2-dng';
const emuDir = '/opt/caduceus-om3-dev/om-emu/emu/src/core';
const cpu = await import(pathToFileURL(resolve(emuDir, 'cpu.mjs')).href);
const mem = await import(pathToFileURL(resolve(emuDir, 'mem.mjs')).href);

const syms = new Map();
for (const ln of execFileSync('readelf', ['-sW', resolve(dir, 'p.elf')], { encoding: 'utf8' }).split('\n')) {
  const f = ln.trim().split(/\s+/);
  if (f.length >= 8 && /^[0-9a-f]{8}$/i.test(f[1])) syms.set(f[7], parseInt(f[1], 16) >>> 0);
}
const sym = n => { const a = syms.get(n); assert.ok(a !== undefined, `missing symbol ${n}`); return a; };
const uncached = n => (sym(n) + 0x40000000) >>> 0;

const rom = readFileSync(resolve(dir, 'main.bin'));
const base = 0x60021020;
const r = cpu.R;
const stack = 0x217000, end = 0x217f00;

const regions = [
  [base, rom.length, 0, mem.K_RAM],
  [0x210000, 0x10000, 0x2100000, mem.K_RAM],
];
const mapped = new Set([0x210000]);
let off = 0x2120000;
for (const p of [
  Math.floor(uncached('s2_a53_avail') / 65536) * 65536,
  Math.floor(uncached('s2_a53_avail') / 65536) * 65536 + 0x10000,
  Math.floor(uncached('it_count') / 65536) * 65536,
  Math.floor(uncached('a7_read_busy') / 65536) * 65536,
  Math.floor(uncached('s2_dcf_dir') / 65536) * 65536,
  Math.floor(sym('MF_CFG_SHIFT') / 65536) * 65536,
  Math.floor(sym('USCLK') / 65536) * 65536,
]) {
  if (!mapped.has(p) && (p + 0x10000 <= base || p >= base + rom.length)) {
    regions.push([p, 0x10000, off, mem.K_RAM]);
    mapped.add(p);
    off += 0x10000;
  }
}
mem.initMemory(off + 0x100000);
for (const [addr, size, o, kind] of regions) mem.addRegion({ base: addr, size, off: o, kind });
mem.dbgWrite(base, rom);

const get = (a, n) => Buffer.from(mem.dbgRead(a, n));
const u32 = a => get(a, 4).readUInt32LE();
const word = (a, v) => { const b = Buffer.alloc(4); b.writeUInt32LE(v >>> 0); mem.dbgWrite(a, b); };
const half = (a, v) => { const b = Buffer.alloc(2); b.writeUInt16LE(v & 0xffff); mem.dbgWrite(a, b); };

function callFn(addr, regs = {}, frame = 32, hook = null, limit = 100000) {
  cpu.resetCpu(0);
  word(stack, end);
  r[cpu.SP] = stack - frame;
  r[0] = regs.d0 ?? 0; r[1] = regs.d1 ?? 0; r[2] = regs.d2 ?? 0; r[3] = regs.d3 ?? 0;
  r[4] = regs.a0 ?? 0; r[5] = regs.a1 ?? 0; r[6] = regs.a2 ?? 0; r[7] = regs.a3 ?? 0;
  r[cpu.PC] = addr;
  for (let n = 0; r[cpu.PC] !== end; n++) {
    const pc = r[cpu.PC];
    assert.ok(n < limit, `runaway at 0x${pc.toString(16)}`);
    if (hook && hook(pc)) continue;
    cpu.step();
  }
  return r[0] >>> 0;
}

const RET4 = 0x219000, RET16 = 0x219010, RET24 = 0x219020, RET24_E0 = 0x219030, RET36 = 0x219040;
mem.dbgWrite(RET4,     Buffer.from([0xdf, 0x00, 4]));
mem.dbgWrite(RET16,    Buffer.from([0xdf, 0xb0, 16]));
mem.dbgWrite(RET24,    Buffer.from([0xdf, 0xf0, 24]));
mem.dbgWrite(RET24_E0, Buffer.from([0xdf, 0xe0, 24]));
mem.dbgWrite(RET36,    Buffer.from([0xdf, 0xf0, 36]));

// 1. Verify s2_a53_check_avail (present -> 1, absent -> 0 with seamless AM33 fallback)
{
  const fopenAddr = sym('fopen'), fcloseAddr = sym('fclose');
  word(uncached('s2_a53_avail'), 0);
  let res = callFn(sym('s2_a53_check_avail'), {}, 4, (pc) => {
    if (pc === fopenAddr) {
      const s = get(r[4], 32).toString('ascii').split('\0')[0];
      assert.equal(s, 'C:\\OM3MOD\\S2SHIFT.DAT');
      r[4] = 0x218800; r[cpu.PC] = RET4; return true;
    }
    if (pc === fcloseAddr) { r[0] = 0; r[cpu.PC] = RET16; return true; }
    return false;
  });
  assert.equal(res, 1, 'S2SHIFT.DAT present -> returns 1');
  assert.equal(u32(uncached('s2_a53_avail')), 1);

  word(uncached('s2_a53_avail'), 0);
  res = callFn(sym('s2_a53_check_avail'), {}, 4, (pc) => {
    if (pc === fopenAddr) { r[4] = 0; r[cpu.PC] = RET4; return true; }
    return false;
  });
  assert.equal(res, 0, 'S2SHIFT.DAT absent -> returns 0 (AM33 fallback)');
  assert.equal(u32(uncached('s2_a53_avail')) | 0, -1);
  console.log('PASS V21-1 s2_a53_check_avail: detects C:\\OM3MOD\\S2SHIFT.DAT and falls back cleanly when absent.');
}

// 2. Verify a7_setup_read immune to full S2RUN log (it_count == 640)
{
  const itTapAddr = sym('it_tap'), a7Nat = sym('a7_native_read');
  let natCalls = 0;
  word(uncached('ir_phase'), 1);
  word(uncached('a7_read_busy'), 0);
  word(uncached('it_count'), 640);
  mem.dbgWrite(0x218000, Buffer.alloc(64));
  callFn(sym('a7_setup_read'), { d0: 0, a0: 0x218000 }, 24, (pc) => {
    if (pc === itTapAddr) { r[cpu.PC] = RET24; return true; }
    if (pc === a7Nat) { natCalls++; r[0] = 0; r[cpu.PC] = RET4; return true; }
    return false;
  });
  assert.equal(natCalls, 1);
  console.log('PASS V21-2 Shift chain immune to full S2RUN log (it_count=640).');
}

// 3. Verify s2_dcf_pick_pair dynamic 299/100/300OMSYS + paired .DNG/.JPG skip
{
  const cntA = sym('dcffnode_count'), getA = sym('dcffnode_get');
  const fopA = sym('fopen'), fclA = sym('fclose');
  const PBUF = 0x218100, FNODE = 0x218200, DNODE = 0x218300;
  function pick(dirN, fileN, exist = new Set()) {
    mem.dbgWrite(PBUF, Buffer.alloc(32));
    mem.dbgWrite(FNODE, Buffer.alloc(64));
    mem.dbgWrite(DNODE, Buffer.alloc(64));
    half(FNODE + 38, fileN); word(FNODE + 8, DNODE); half(DNODE + 22, dirN);
    const chosen = callFn(sym('s2_dcf_pick_pair'), { a0: PBUF }, 32, (pc) => {
      if (pc === cntA) { r[0] = 10; r[cpu.PC] = RET24_E0; return true; }
      if (pc === getA) { r[4] = FNODE; r[cpu.PC] = RET36; return true; }
      if (pc === fopA) {
        const s = get(r[4], 32).toString('ascii').split('\0')[0];
        r[4] = exist.has(s) ? 0x218800 : 0; r[cpu.PC] = RET4; return true;
      }
      if (pc === fclA) { r[0] = 0; r[cpu.PC] = RET16; return true; }
      return false;
    });
    return { chosen, path: get(PBUF, 32).toString('ascii').split('\0')[0] };
  }
  word(uncached('s2_dcf_dir'), 299); word(uncached('s2_jpg_seq'), 9999);
  const r1 = pick(300, 5, new Set(['C:\\DCIM\\300OMSYS\\P3000006.JPG', 'C:\\DCIM\\300OMSYS\\P3000007.DNG']));
  assert.equal(r1.chosen, 8);
  assert.equal(r1.path, 'C:\\DCIM\\300OMSYS\\P3000008.DNG');
  console.log('PASS V21-3 s2_dcf_pick_pair: dynamic 300OMSYS rollover + paired .DNG/.JPG collision skip.');
}

// 4. Verify s2_orf_fmt_path formats "C:\DCIM\NNNOMSYS\PNNNMMMM.ORF" from 1-based fnode index
{
  const getA = sym('dcffnode_get');
  const PBUF = 0x218100, FNODE = 0x218200, DNODE = 0x218300;
  mem.dbgWrite(PBUF, Buffer.alloc(32));
  mem.dbgWrite(FNODE, Buffer.alloc(64));
  mem.dbgWrite(DNODE, Buffer.alloc(64));
  half(FNODE + 38, 9899); word(FNODE + 8, DNODE); half(DNODE + 22, 299);
  let gotIdx = -1;
  const fnum = callFn(sym('s2_orf_fmt_path'), { d0: 42, a0: PBUF }, 32, (pc) => {
    if (pc === getA) {
      assert.equal(r[0], 0, 'media=0');
      gotIdx = r[1];
      r[4] = FNODE; r[cpu.PC] = RET36; return true;
    }
    return false;
  });
  assert.equal(gotIdx, 42);
  assert.equal(fnum, 9899);
  assert.equal(get(PBUF, 32).toString('ascii').split('\0')[0], 'C:\\DCIM\\299OMSYS\\P2999899.ORF');
  console.log('PASS v0.5.0-4 s2_orf_fmt_path: formatted C:\\DCIM\\299OMSYS\\P2999899.ORF cleanly.');
}

// 5. Verify s2_dng_on_frame makes ZERO Pool-0 calls and ZERO s2_dng_stash_frame calls when s2_a53_avail==1
{
  const onFrame = sym('s2_dng_on_frame');
  const poolAlloc = sym('s2_pool_alloc');
  const stashFn = sym('s2_dng_stash_frame');
  const blendFn = sym('s2_dng_blend_frame');
  const buildHdr = sym('s2_dng_build_hdr');
  const flushFn = sym('FLUSH');
  const lgUms = sym('lg_ums');

  word(sym('MF_CFG_SHIFT'), 2);                /* 4-corner shift mode */
  word(uncached('s2_a53_avail'), 1);
  word(uncached('s2_dng_idx'), 0);
  word(uncached('s2_dng_ready'), 0);
  word(uncached('s2_dng_buf'), 0x214000);      /* pretend Pool-3 canvas already allocated */
  word(uncached('s2_dng_raw_buf'), 0x614000);
  word(uncached('s2_dng_mode'), 2);

  const CIC = 0x218400;
  mem.dbgWrite(CIC, Buffer.alloc(64));
  word(CIC, 0x90000000);

  let pool0Calls = 0, stashCalls = 0, blendCalls = 0;
  const RET64 = 0x219050, RET40 = 0x219060, RET0 = 0x219070;
  mem.dbgWrite(RET64, Buffer.from([0xdf, 0xf0, 64]));
  mem.dbgWrite(RET40, Buffer.from([0xdf, 0xf0, 40]));
  mem.dbgWrite(RET0,  Buffer.from([0xdf, 0x00, 0]));

  for (let st = 0; st < 4; st++) {
    callFn(onFrame, { a0: CIC }, 64, (pc) => {
      if (pc === poolAlloc) { if (r[5] === 0) pool0Calls++; r[0] = 0; r[cpu.PC] = RET64; return true; }
      if (pc === stashFn)   { stashCalls++; r[cpu.PC] = RET64; return true; }
      if (pc === blendFn)   { blendCalls++; r[cpu.PC] = RET64; return true; }
      if (pc === buildHdr)  { r[cpu.PC] = RET40; return true; }
      if (pc === flushFn)   { r[cpu.PC] = RET16; return true; }
      if (pc === lgUms)     { r[0] = 100; r[cpu.PC] = RET0; return true; }
      return false;
    });
  }
  assert.equal(pool0Calls, 0, 'MUST have ZERO Pool-0 allocations during capture!');
  assert.equal(stashCalls, 0, 'MUST have ZERO s2_dng_stash_frame calls during capture!');
  assert.equal(blendCalls, 0, 'MUST skip AM33 blend when A53 ORF streaming is active!');
  assert.equal(u32(uncached('s2_dng_idx')), 4, 'all 4 frames counted');
  assert.equal(u32(uncached('s2_dng_ready')), 1, 's2_dng_ready raised after 4th frame');
  console.log('PASS v0.5.0-5 s2_dng_on_frame: 4-frame burst with ZERO Pool-0 alloc, ZERO DMA stash, s2_dng_ready=1.');
}

console.log('ALL v0.5.0 OM-EMU CHECKS PASSED!');

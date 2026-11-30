// Runs the actual MN10300 instructions with ordinary file-registration shapes
// in mapped RAM. No release, storage service or sensor is simulated by this test.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const { OM3_EMU: emu, OM3_TOOLCHAIN: tc } = process.env;
assert.ok(emu && tc, 'load the environment from research/setup.sh first');
const pin = readFileSync(new URL('../../../tools/emulator/om-emu.pin', import.meta.url), 'utf8').split(/\s+/)[0];
assert.equal(execFileSync('git', ['-C', emu, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), pin);
const cpu = await import(pathToFileURL(join(emu, 'src/core/cpu.mjs')));
const mem = await import(pathToFileURL(join(emu, 'src/core/mem.mjs')));
const dir = mkdtempSync(join(tmpdir(), 'om3-shoot-'));
const tool = (name, ...args) => execFileSync(join(tc, name), args, { cwd: dir, encoding: 'utf8' });
try {
  const source = fileURLToPath(new URL('shoot.inc', import.meta.url));
  const names = ['step_shot_event', 'step_registered_orf'];
  const wrappers = names.map(n => 'call_' + n + ':\n call ' + n + ',[d2,d3,a2,a3],16\nback_' + n + ':\n nop');
  writeFileSync(join(dir, 'start.s'), '.text\n' + wrappers.join('\n') + '\n');
  tool('gas/as-new', '-o', 'start.o', 'start.s');
  tool('gas/as-new', '-o', 'shoot.o', source);
  tool('ld/ld-new', '-Ttext=0x10000', '-e', 'step_shot_event', '-o', 'shoot.elf', 'start.o', 'shoot.o');
  tool('binutils/objcopy', '-O', 'binary', '-j', '.text', 'shoot.elf', 'shoot.bin');
  const symbols = Object.fromEntries(tool('binutils/nm-new', 'shoot.elf').split('\n')
    .map(line => line.match(/^([0-9a-f]+) [tT] (\S+)$/)).filter(Boolean)
    .map(([, addr, name]) => [name, parseInt(addr, 16)]));
  const code = readFileSync(join(dir, 'shoot.bin'));
  const ram = 0x20000, state = ram, msg = ram + 0x80, block = ram + 0x100;
  const fn = ram + 0x180, folder = ram + 0x200, stack = ram + 0x800;
  mem.initMemory(0x30000);
  mem.addRegion({ base: 0x10000, size: code.length, off: 0, kind: mem.K_ROM });
  mem.addRegion({ base: ram, size: 0x1000, off: 0x4000, kind: mem.K_RAM });
  mem.dbgWrite(0x10000, code);
  cpu.resetCpu(0);
  const u32 = (address, n) => { const b = Buffer.alloc(4); b.writeUInt32LE(n); mem.dbgWrite(address, b); };
  const get = address => Buffer.from(mem.dbgRead(address, 4)).readUInt32LE();
  const copy = (address, s) => mem.dbgWrite(address, Buffer.from(s, 'ascii'));
  function invoke(name, d0, d1, a0, a1) {
    const r = cpu.R;
    r[0] = d0; r[1] = d1; r[4] = a0; r[5] = a1; r[cpu.SP] = stack;
    r[cpu.PC] = symbols['call_' + name];
    const calleeSaved = [2, 3, 6, 7].map(i => r[i] = 0x43000200 + i);
    for (let n = 0; r[cpu.PC] !== symbols['back_' + name]; n++) {
      assert.ok(n < 180, name + ' did not return');
      cpu.step();
    }
    assert.equal(r[cpu.SP], stack);
    assert.deepEqual([2, 3, 6, 7].map(i => r[i]), calleeSaved);
    return r[0] >>> 0;
  }
  const registered = (status = 0) => invoke(names[1], status, 0, msg, 0);
  const send = (ev, exif, key = 0) => invoke(names[0], ev, exif, state, key);
  const clear = () => mem.dbgWrite(state, Buffer.alloc(20));
  u32(msg + 8, 0x33); u32(msg + 12, block); u32(block + 24, fn);
  u32(fn + 8, folder); u32(fn + 38, 2116); u32(fn + 48, 23000000);
  u32(fn + 44, 77); u32(folder + 22, 100);
  copy(fn + 20, 'JPG'); assert.equal(registered(), 0);
  copy(fn + 20, 'ORI'); assert.equal(registered(), 0);
  copy(fn + 20, 'ORF'); const first = registered(); assert.equal(first, (100 << 16) + 2116);
  assert.equal(registered(1), 0); assert.equal(registered(0xfff0), 0);
  u32(msg + 8, 0x32); assert.equal(registered(), 0); u32(msg + 8, 0x33);
  u32(fn + 48, 0); assert.equal(registered(), 0); u32(fn + 48, 23000000);
  u32(folder + 22, 99); assert.equal(registered(), 0); u32(folder + 22, 100);

  for (let i = 0; i < 3; i++) {
    assert.equal(send(11, i), 1);
    assert.equal(send(5, i), 1); assert.equal(send(6, i), 1);
    assert.equal(send(3, i), 2);
    assert.equal(send(10, i), 2);                   // stale reply
    if (i) assert.equal(send(12, i, first + i - 1), 2);
    const events = [[4, 12, 10], [12, 4, 10], [10, 12, 4]][i];
    for (const [idx, ev] of events.entries()) {
      assert.equal(send(ev, i + 1, ev === 12 ? first + i : 0), idx === 2 ? 3 : 2);
    }
    assert.equal(get(state + 16), first + i);
  }
  clear(); send(11, 0); send(3, 0); send(4, 0);
  assert.equal(send(10, 1), 2, 'JPEG-only with EXIF never completes');
  assert.equal(send(3, 1), 4, 'second exposure before confirmation fails');
  assert.equal(send(11, 1), 4, 'failed sequence cannot rearm');
  clear(); send(11, 1); send(3, 1); send(12, 2, first);
  assert.equal(send(12, 2, first), 2);
  assert.equal(send(12, 2, first + 1), 4);
  clear(); send(11, 0); send(3, 0); assert.equal(send(12, 2, first), 4);
  clear(); send(11, 0); assert.equal(send(13, 0), 4);
  console.log('PASS: ORF DCF qualification, three manual shot windows, missing/duplicate/stale replies and cancellation.');
} finally {
  rmSync(dir, { recursive: true, force: true });
}

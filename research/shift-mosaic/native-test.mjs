// Assemble MN10300 caller stubs and map only the requested code. With
// --firmware-build DIR the emulator executes verified byte ranges of main.bin.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

export async function loadNative(modules) {
  const args = process.argv.slice(2);
  if (args.length && (args.length !== 2 || args[0] !== '--firmware-build')) {
    throw new Error('Expected no arguments or --firmware-build DIR');
  }
  const emu = process.env.OM3_EMU;
  const tc = process.env.OM3_TOOLCHAIN;
  if (!emu || !tc) throw new Error('Set OM3_EMU and OM3_TOOLCHAIN from the environment written by research/setup.sh.');
  const pin = readFileSync(new URL('../../tools/emulator/om-emu.pin', import.meta.url), 'utf8').split(/\s+/)[0];
  assert.equal(execFileSync('git', ['-C', emu, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), pin,
    'om-emu revision differs from this checkout’s pin');
  const sourceDir = fileURLToPath(new URL('../../firmware/experimental/shift-mosaic/', import.meta.url));
  const cpu = await import(pathToFileURL(resolve(emu, 'src/core/cpu.mjs')));
  const mem = await import(pathToFileURL(resolve(emu, 'src/core/mem.mjs')));
  const dir = mkdtempSync(join(tmpdir(), 'om3-mosaic-cpu-'));
  const run = (tool, ...argv) => execFileSync(join(tc, tool), argv, { cwd: dir, encoding: 'utf8' });
  const symbol = (symbols, name) => {
    const match = symbols.match(new RegExp('^([0-9a-fA-F]+) [Tt] ' + name + '$', 'm'));
    assert.ok(match, 'missing code symbol: ' + name);
    return parseInt(match[1], 16);
  };
  const code = 0x10000;
  try {
    const wrappers = modules.map(({ fn, frame }) =>
      `.global test_${fn}, return_${fn}\ntest_${fn}:\n call ${fn},${frame}\nreturn_${fn}:\n nop\n`);
    writeFileSync(join(dir, 'caller.s'), '.text\n' + wrappers.join(''));
    writeFileSync(join(dir, 'test.ld'), `ENTRY(test_${modules[0].fn})
SECTIONS { . = ${code}; .text : { *(.text*) *(.rodata*) } }
`);
    run('gas/as-new', '-o', 'caller.o', 'caller.s');
    const link = [];
    const firmwareRanges = [];
    if (args.length) {
      const build = resolve(args[1]);
      const elf = join(build, 'p.elf');
      const symbols = run('binutils/nm-new', elf);
      const fields = run('binutils/objdump', '-h', elf).match(/^\s*\d+\s+\.ext13\s+([\da-f]+)\s+([\da-f]+)\s/m);
      assert.ok(fields, 'missing linked .ext13 section');
      const base = parseInt(fields[2], 16);
      const sectionEnd = base + parseInt(fields[1], 16);
      run('binutils/objcopy', '-O', 'binary', '-j', '.ext13', elf, 'ext13.bin');
      const ext13 = readFileSync(join(dir, 'ext13.bin'));
      const main = readFileSync(join(build, 'main.bin'));
      const mainBase = 0x60021020; // firmware/build.py P.BASE
      for (const { fn, end } of modules) {
        const first = symbol(symbols, fn);
        const last = symbol(symbols, end);
        assert.ok(base <= first && first < last && last <= sectionEnd, 'invalid linked range for ' + fn);
        const image = main.subarray(first - mainBase, last - mainBase);
        assert.equal(image.length, last - first);
        assert.deepEqual(image, ext13.subarray(first - base, last - base), fn + ': main.bin differs from linked ELF');
        firmwareRanges.push({ address: first, bytes: image });
        link.push('--defsym=' + fn + '=' + first);
        console.log(`Using ${image.length} checked main.bin bytes for ${fn} at 0x${first.toString(16)}`);
      }
    } else {
      for (const { file } of modules) {
        run('gas/as-new', '-o', file + '.o', join(sourceDir, file));
        link.push(file + '.o');
      }
    }
    run('ld/ld-new', '-T', 'test.ld', '-o', 'test.elf', 'caller.o', ...link);
    run('binutils/objcopy', '-O', 'binary', '-j', '.text', 'test.elf', 'test.bin');
    const symbols = run('binutils/nm-new', 'test.elf');
    const entries = {};
    for (const { fn } of modules) {
      entries[fn] = { caller: symbol(symbols, 'test_' + fn), returned: symbol(symbols, 'return_' + fn) };
    }
    mem.initMemory(0x400000);
    const codeBytes = readFileSync(join(dir, 'test.bin'));
    mem.addRegion({ base: code, size: codeBytes.length, off: 0, kind: mem.K_ROM });
    mem.dbgWrite(code, codeBytes);
    let physical = 0x40000;
    for (const { address, bytes } of firmwareRanges) {
      physical += ((address - physical) & 3);
      mem.addRegion({ base: address, size: bytes.length, off: physical, kind: mem.K_ROM });
      mem.dbgWrite(address, bytes);
      physical += bytes.length;
    }
    cpu.resetCpu(0);
    return { cpu, mem, entries, pin };
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
}

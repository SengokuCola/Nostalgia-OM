// Exercise planner geometry, coverage and bounds on the MN10300 processor.
import assert from 'node:assert/strict';
import { loadNative } from './native-test.mjs';

const { cpu, mem, entries } = await loadNative([
  { file: 'plan.s', fn: 'mosaic_plan_row', end: 'mosaic_plan_end', frame: '[],0' },
]);
const entry = entries.mosaic_plan_row;
const request = 0x100000, descriptor = 0x100200, stack = 0x100600;
mem.addRegion({ base: request, off: request, size: 2048, kind: mem.K_RAM });

function invoke(header, frames, success) {
  const words = [...header, ...frames.flat()];
  const bytes = Buffer.alloc(words.length * 4);
  words.forEach((v, i) => bytes.writeUInt32LE(v >>> 0, i * 4));
  mem.dbgWrite(request, bytes);
  mem.dbgWrite(descriptor, Buffer.alloc(156, 0xad));
  const r = cpu.R;
  r[cpu.A0] = request; r[5] = descriptor; r[cpu.SP] = stack; r[cpu.PC] = entry.caller;
  const saved = [r[2], r[3], r[6], r[7]];
  for (let steps = 0; r[cpu.PC] !== entry.returned; steps++) {
    assert.ok(steps < 5000, 'planner did not return');
    cpu.step();
  }
  assert.equal(r[cpu.D0], success ? 1 : 0);
  assert.equal(r[cpu.SP], stack);
  assert.deepEqual([r[2], r[3], r[6], r[7]], saved);
  assert.deepEqual(Buffer.from(mem.dbgRead(request, bytes.length)), bytes);
  const out = Buffer.from(mem.dbgRead(descriptor, 156));
  const count = out.readUInt32LE(4);
  if (!success) {
    assert.equal(count, 0, 'incomplete descriptor became visible');
    return;
  }
  assert.equal(out.readUInt32LE(), header[2]);
  assert.equal(out.readUInt32LE(8), header[5]);
  const spans = [];
  for (let n = 0; n < count; n++) {
    spans.push([0, 1, 2, 3].map(i => out.readUInt32LE(12 + n * 16 + i * 4)));
  }
  return spans;
}

// Real memory at the source addresses is unnecessary: this stage only needs
// the shape and measured placement of each frame.
const frames = [
  [0x200000, 32, 12, 8, 0, -4],
  [0x300000, 36, 12, 8, -5, -4],
  [0x400000, 40, 12, 8, 5, -4],
];
const header = [-4, -3, 20, 6, 2, 44, 3];
assert.deepEqual(invoke(header, frames, true), [
  [0x300000 + 3 * 36, 12, 1, 11],
  [0x400000 + 3 * 40, 12, 2, 9],
]);

function changed(words, index, value) {
  return words.map((original, i) => i === index ? value : original);
}
for (const [index, value] of [
  [0, 0x7ffffffc], [1, 0x7fffffff], [2, 8194], [2, 19], [3, 0],
  [4, 6], [4, -1], [5, 39], [6, 4], [0, -6], [1, 9],
]) {
  invoke(changed(header, index, value), frames, false);
}
for (const [index, value] of [
  [0, 0], [0, 3], [1, 22], [1, 16], [1, 0x40000000], [0, 0xffffffc0],
  [2, 7], [3, 0], [4, 0x7fffffff], [5, 0x7fffffff],
]) {
  invoke(header, [changed(frames[0], index, value), ...frames.slice(1)], false);
}
// The first frame supplies several columns, then there is a real interior gap.
invoke([-5, -3, 24, 6, 2, 48, 3],
  [frames[1], changed(frames[0], 4, 16), changed(frames[2], 4, 15)], false);
console.log('Native row planner passed exact spans, signed coordinates, gaps, bad geometry and overflow checks.');

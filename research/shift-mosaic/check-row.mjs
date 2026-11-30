// node research/shift-mosaic/check-row.mjs [--firmware-build DIR]
import assert from 'node:assert/strict';
import { loadNative } from './native-test.mjs';

const { cpu, mem, entries } = await loadNative([
  { file: 'row.s', fn: 'mosaic_compose_row', end: 'mosaic_row_end', frame: '[d2,d3,a2,a3],16' },
]);
const { caller, returned } = entries.mosaic_compose_row;
const header = 0x100000, dest = 0x110000, src = 0x120000, stack = 0x160080;
const maxBytes = 2 * 8192;
mem.addRegion({ base: header, size: 12 + 16 * 9, off: header, kind: mem.K_RAM });
mem.addRegion({ base: dest, size: maxBytes + 4, off: dest, kind: mem.K_RAM });
mem.addRegion({ base: stack - 128, size: 256, off: stack - 128, kind: mem.K_RAM });
for (let i = 0; i < 9; i++) {
  const base = src + i * maxBytes;
  mem.addRegion({ base, size: maxBytes, off: base, kind: mem.K_RAM });
}

const fill = 0xba;
let calls = 0;
function call(width, spans, mutate = () => {}, { output = dest, descriptor = header } = {}) {
  const words = Buffer.alloc(12 + 16 * spans.length);
  const put = (offset, value) => words.writeUInt32LE(value >>> 0, offset);
  put(0, width); put(4, spans.length); put(8, width * 2);
  for (const [index, span] of spans.entries()) {
    const row = src + index * maxBytes;
    mem.dbgWrite(row, span.row);
    const offset = 12 + index * 16;
    put(offset, row); put(offset + 4, span.row.length / 2);
    put(offset + 8, span.first); put(offset + 12, span.count);
  }
  mutate(put);
  mem.dbgWrite(header, words);
  mem.dbgWrite(dest, Buffer.alloc(maxBytes + 4, fill));
  const r = cpu.R;
  for (const k of [2, 3, 6, 7]) r[k] = 0x12340000 + k;
  r[cpu.A0] = descriptor; r[5] = output; r[cpu.SP] = stack; r[cpu.PC] = caller;
  for (let steps = 0; r[cpu.PC] !== returned; steps++) {
    if (steps > 100000) throw new Error('row composer did not return');
    cpu.step();
  }
  for (const k of [2, 3, 6, 7]) assert.equal(r[k], 0x12340000 + k);
  assert.equal(r[cpu.SP], stack);
  calls++;
  return r[cpu.D0];
}

function generateRow(width, seed) {
  const bytes = Buffer.alloc(2 * width);
  let v = seed;
  for (let j = 0; j < bytes.length; j++) {
    v = (Math.imul(1664525, v) + 1013904223) >>> 0;
    bytes[j] = v >>> 24;
  }
  return bytes;
}

// Pixel-based oracle: unpack three channels at each original coordinate,
// concatenate the spans, then recompute 4:2:2 from each pair of output pixels.
function reference(spans) {
  const pixels = [];
  for (const { row, first, count } of spans) {
    for (let x = first; x < first + count; x++) {
      const pair = 4 * Math.floor(x / 2);
      pixels.push([row[2 * x], row[pair + 1], row[pair + 3]]);
    }
  }
  const out = Buffer.alloc(2 * pixels.length);
  for (let i = 0; i < pixels.length; i += 2) {
    const [y0, cb0, cr0] = pixels[i], [y1, cb1, cr1] = pixels[i + 1];
    out.set([y0, (cb0 + cb1 + 1) >> 1, y1, (cr0 + cr1 + 1) >> 1], 2 * i);
  }
  return out;
}

function check(spans) {
  const expected = reference(spans);
  const width = expected.length / 2;
  assert.equal(call(width, spans), 1);
  assert.deepEqual(Buffer.from(mem.dbgRead(dest, expected.length)), expected);
  assert.deepEqual(Buffer.from(mem.dbgRead(dest + expected.length, 4)), Buffer.alloc(4, fill), 'wrote after destination');
}

const rows = Array.from({ length: 9 }, (_, i) => generateRow(5184, i + 1));
const span = (i, first, count) => ({ row: rows[i], first, count });
check([span(0, 0, 5184)]);
check([span(0, 455, 4728)]);
check([span(0, 0, 455), span(1, 0, 5184), span(2, 4729, 455)]);
check([span(0, 0, 1), span(1, 5, 1), span(2, 5183, 1), span(3, 4, 1), span(4, 17, 1),
  span(5, 18, 1), span(6, 0, 1), span(7, 20, 1), span(8, 15, 2)]);
check([{ row: generateRow(8192, 991), first: 0, count: 8192 }]);
for (let firstA = 0; firstA < 4; firstA++) {
  for (let firstB = 0; firstB < 4; firstB++) {
    for (let len = 1; len <= 8; len++) check([span(0, firstA, len), span(1, firstB, 10 - len)]);
  }
}

// A bad span at the end must not leave a partially filled first span.
const valid = [span(0, 0, 10), span(1, 0, 10)];
const second = 28;
for (const [field, value] of [
  [0, 0], [0, 1], [0, 19], [0, 8194], [4, 0], [4, 10], [8, 39],
  [second, 0], [second, src + 2], [second, dest], [second, dest - 4], [second, 0xfffffff0],
  [second + 4, 0], [second + 4, 3], [second + 4, 8194], [second + 8, -1],
  [second + 8, 5184], [second + 8, 5180], [second + 12, 0], [second + 12, 9],
  [second + 12, 11], [second + 12, -1],
]) {
  assert.equal(call(20, valid, put => put(field, value)), 0, 'accepted invalid field at ' + field);
  assert.deepEqual(Buffer.from(mem.dbgRead(dest, 44)), Buffer.alloc(44, fill));
}
for (const pointers of [{ output: 0 }, { output: dest + 2 }, { output: 0xfffffff8 }, { output: header + 4 },
  { descriptor: 0 }, { descriptor: header + 2 }, { descriptor: 0xfffffff8 }]) {
  assert.equal(call(20, valid, undefined, pointers), 0);
}
console.log(`PASS: ${calls} native row calls, including odd-phase seams, both chroma channels and rejected rows.`);

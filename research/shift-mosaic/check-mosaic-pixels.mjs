// The CPU's planner writes a descriptor into RAM. Its compositor reads those
// exact bytes, with no host translation or modification between calls.
import assert from 'node:assert/strict';
import { loadNative } from './native-test.mjs';

const { cpu, mem, entries } = await loadNative([
  {file: 'plan.s', fn: 'mosaic_plan_row', end: 'mosaic_plan_end', frame: '[],0'},
  {file: 'row.s', fn: 'mosaic_compose_row', end: 'mosaic_row_end', frame: '[d2,d3,a2,a3],16'},
]);
mem.addRegion({ base: 0x20000, off: 0x100000, size: 0x40000, kind: mem.K_RAM });
const request = 0x20010, descriptor = 0x20400, dest = 0x48000, stack = 0x22400;
function invoke(entry, arg0, arg1) {
  const r = cpu.R;
  r[cpu.A0] = arg0; r[5] = arg1; r[cpu.SP] = stack;
  r[cpu.PC] = entries[entry].caller;
  const end = entries[entry].returned;
  for (let steps = 0; r[cpu.PC] !== end; steps++) {
    assert.ok(steps < 2000000, entry + ' did not return');
    cpu.step();
  }
  assert.equal(r[cpu.D0], 1, entry + ' rejected its input');
  assert.equal(r[cpu.SP], stack);
}

const yCode = (x, y) => (17*x + 19*y + 31) & 255;
const cb = (evenX, y, frame) => (71 + evenX*9 + y*5 + 3*frame) & 255;
const cr = (evenX, y, frame) => (213 - evenX*7 + y*11 + 5*frame) & 255;

let nextSparseBase = 0x02000000, nextBacking = 0x180000;
function runFixture(label, positions, aspect, inset = 0, nativeSize = false) {
  const w = nativeSize ? 5184 : 72, h = nativeSize ? 3888 : 54, pitch = 2*w + 8;
  const frames = positions.map(([x, y], i) => ({x, y, i,
    base: nativeSize ? nextSparseBase + i*0x03000000 : 0x28000 + i*0x2200}));
  if (nativeSize) nextSparseBase += frames.length*0x03000000;
  const left = Math.min(...frames.map(f => f.x)) + inset, minY = Math.min(...frames.map(f => f.y));
  const width = Math.max(...frames.map(f => f.x+w)) - inset - left;
  const height = Math.round(width * aspect[1] / aspect[0]);
  const top = minY + Math.floor((Math.max(...frames.map(f => f.y + h)) - minY - height) / 2);
  assert.equal(width % 2, 0);
  const words = [left, top, width, height, 0, 2*width, frames.length];
  for (const f of frames) words.push(f.base, pitch, w, h, f.x, f.y);
  const req = Buffer.alloc(4*words.length);
  words.forEach((v, i) => req.writeInt32LE(v, 4*i));
  let oddSeams = 0, crossFramePairs = 0;
  const rows = nativeSize ? [0, Math.floor(height/2), height-1] : Array.from({length: height}, (_,i) => i);
  for (const row of rows) {
    const y = top + row;
    for (const f of frames) {
      if (y < f.y || y >= f.y+h) continue;
      const address = f.base + pitch*(y-f.y);
      const pixels = Buffer.alloc(pitch, 0xa9);
      for (let ix = 0; ix < w; ix += 2) {
        const wx = ix+f.x;
        pixels.set([yCode(wx,y), cb(wx,y,f.i), yCode(wx+1,y), cr(wx,y,f.i)], 2*ix);
      }
      // For full capture geometry, back just the three rows under test. Their
      // absolute addresses still use native width, height, pitch and signed pose.
      if (nativeSize) {
        mem.addRegion({base: address, size: pitch, off: nextBacking, kind: mem.K_RAM});
        nextBacking += pitch;
      }
      mem.dbgWrite(address, pixels);
    }
    req.writeUInt32LE(row, 16);
    mem.dbgWrite(request, req);
    mem.dbgWrite(descriptor, Buffer.alloc(156, 0xcd));
    mem.dbgWrite(dest - 4, Buffer.alloc(2*width+8, 0x9d));
    invoke('mosaic_plan_row', request, descriptor);
    invoke('mosaic_compose_row', descriptor, dest);

    // Independently find the source at each world position. The planner owns a run
    // until its right edge, then selects the furthest-reaching covering input.
    let owner;
    const samples = [];
    for (let x = left; x < left + width; x++) {
      if (!owner || x >= owner.x+w) {
        const covering = frames.filter(f => f.y <= y && y < f.y+h && f.x <= x && x < f.x+w);
        assert.ok(covering.length, 'fixture has a hole');
        owner = covering.reduce((a,b) => b.x > a.x ? b : a);
        if ((x-left) % 2) oddSeams++;
      }
      const nativePair = x - ((x - owner.x) % 2);
      samples.push([yCode(x,y), cb(nativePair,y,owner.i), cr(nativePair,y,owner.i), owner.i]);
    }
    const expected = Buffer.alloc(2*width);
    for (let x = 0; x < width; x += 2) {
      const a = samples[x], b = samples[x+1];
      if (a[3] !== b[3]) crossFramePairs++;
      expected.set([a[0], Math.round((a[1]+b[1])/2), b[0], Math.round((a[2]+b[2])/2)], 2*x);
    }
    const guarded = Buffer.from(mem.dbgRead(dest-4, expected.length+8));
    assert.deepEqual(guarded.subarray(4, -4), expected, label + ' row ' + row);
    assert.deepEqual(guarded.subarray(0, 4), Buffer.alloc(4, 0x9d));
    assert.deepEqual(guarded.subarray(-4), Buffer.alloc(4, 0x9d));
  }
  console.log(label + ': ' + width + 'x' + height + ', ' + rows.length + ' rows, ' + (2*width*rows.length) +
    ' matched native 4:2:2 bytes, ' + crossFramePairs + ' pairs crossed an input seam.');
  return oddSeams;
}
// Signed, measured-style native positions (7 pixels from centre). The test uses
// even-width frames with padded strides, different per-frame chroma and subpixel-pair phase.
const three = [[0,0], [-7,0], [7,0]];
const nine = [[0,0], [-7,0], [-7,-5], [0,-5], [7,-5], [7,0], [7,5], [0,5], [-7,5]];
runFixture('XPan', three, [65,24]);
runFixture('3:2', nine, [3,2]);
// A one-column edge trim places the seam inside an output chroma pair.
assert.ok(runFixture('XPan edge trim', three, [65,24], 1) > 0);
const fullPose = p => p.map(([x,y]) => [Math.sign(x)*455, Math.sign(y)*455]);
runFixture('native XPan geometry', fullPose(three), [65,24], 0, true);
runFixture('native 3:2 geometry', fullPose(nine), [3,2], 0, true);

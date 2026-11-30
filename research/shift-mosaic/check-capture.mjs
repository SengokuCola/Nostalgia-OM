// node research/shift-mosaic/check-capture.mjs [--firmware-build BUILD_DIR]
// Uses the configured research/setup.sh environment.
// Assemble the same sequencer a firmware adapter would call, then exercise it in
// the pinned om-emu MN10300 interpreter. Only code, a request record, a feedback
// pair and a short stack are mapped. No stock ROM, peripherals or SD card.
import assert from 'node:assert/strict';
import { loadNative } from './native-test.mjs';

const { cpu, mem, entries, pin } = await loadNative([
  { file: 'capture.s', fn: 'mosaic_step', end: 'mosaic_end', frame: '[],0' },
]);
const module = entries.mosaic_step;
const record = 0x20010;
const feedback = 0x21000;
const stack = 0x22080;
mem.addRegion({ base: record, size: 36, off: 0x8000, kind: mem.K_RAM });
mem.addRegion({ base: feedback, size: 8, off: 0x8100, kind: mem.K_RAM });
mem.addRegion({ base: stack - 128, size: 256, off: 0x8200, kind: mem.K_RAM });

const phase = { idle: 0, move: 1, shoot: 2, restore: 3, done: 4, aborted: 5, recovery: 6 };
const event = { grid: 1, xpan: 2, atTarget: 3, saved: 4, cancel: 5, restored: 6, fail: 7 };
const centre = [0, 0];
const left = [-455, 0];
const right = [455, 0];
const poses = {
  [event.grid]: [centre, left, [-455, -455], [0, -455], [455, -455], right, [455, 455], [0, 455], [-455, 455]],
  [event.xpan]: [centre, left, right],
};

function state() {
  const raw = mem.dbgRead(record, 36);
  const view = new DataView(raw.buffer, raw.byteOffset, raw.byteLength);
  const word = i => view.getInt32(4 * i, true);
  return { phase: word(0), ticket: word(1), mode: word(2), saved: word(3),
    target: [word(4), word(5)], aborted: word(6), measured: [word(7), word(8)] };
}

let calls = 0;
function send(message, { ticket = state().ticket, measured, accepted = true } = {}) {
  const before = state();
  const sample = Buffer.alloc(8);
  if (measured) {
    sample.writeInt32LE(measured[0], 0);
    sample.writeInt32LE(measured[1], 4);
    mem.dbgWrite(feedback, sample);
  }
  const r = cpu.R;
  const preserved = [0x22222222, 0x33333333, 0x66666666, 0x77777777];
  r[2] = preserved[0]; r[3] = preserved[1]; r[6] = preserved[2]; r[7] = preserved[3];
  r[cpu.D0] = message; r[1] = ticket;
  r[cpu.A0] = record; r[5] = measured ? feedback : 0;
  r[cpu.PC] = module.caller; r[cpu.SP] = stack;
  for (let steps = 0; r[cpu.PC] !== module.returned; steps++) {
    assert.ok(steps < 256, 'mosaic_step did not return');
    cpu.step();
  }
  calls++;
  assert.equal(r[cpu.D0], Number(accepted), 'unexpected event result for event ' + message);
  assert.equal(r[cpu.SP], stack, 'stack pointer changed');
  assert.deepEqual([r[2], r[3], r[6], r[7]], preserved, 'callee-saved register changed');
  if (measured) assert.deepEqual(Buffer.from(mem.dbgRead(feedback, 8)), sample, 'feedback overwritten');
  const after = state();
  if (accepted) assert.equal(after.ticket, (before.ticket + 1) | 0);
  else assert.deepEqual(after, before, 'rejected event mutated the record');
  return after;
}

function start(mode) {
  const s = send(mode);
  assert.equal(s.phase, phase.move);
  assert.equal(s.mode, mode);
  assert.equal(s.aborted, 0);
  assert.equal(s.saved, 0);
  assert.deepEqual(s.target, centre);
}

function complete(mode) {
  start(mode);
  for (const [index, target] of poses[mode].entries()) {
    assert.deepEqual(state().target, target);
    assert.equal(state().saved, index);
    const ticket = state().ticket;
    const measured = [target[0] + 4, target[1] - 4]; // Inclusive tolerance; preserve actual, not nominal, position.
    const ready = send(event.atTarget, { measured });
    assert.equal(ready.phase, phase.shoot);
    assert.deepEqual(ready.measured, measured);
    send(event.atTarget, { ticket, measured, accepted: false });
    const next = send(event.saved);
    assert.equal(next.saved, index + 1);
    assert.equal(next.phase, index + 1 === poses[mode].length ? phase.restore : phase.move);
    send(event.saved, { ticket: ready.ticket, accepted: false });
  }
  assert.deepEqual(state().target, centre);
  assert.equal(send(event.restored).phase, phase.done);
  assert.equal(state().saved, poses[mode].length);
}

function expectAbort() {
  const s = state();
  assert.equal(s.phase, phase.restore);
  assert.equal(s.aborted, 1);
  assert.deepEqual(s.target, centre);
  assert.equal(send(event.restored).phase, phase.aborted);
}

function test(name, check) {
  mem.dbgWrite(record, Buffer.alloc(36));
  check();
  console.log('PASS ' + name);
}

test('nine exposures in a grid, then a new three-exposure XPan session', () => {
  complete(event.grid);
  complete(event.xpan);
});
test('stale, out-of-order and unknown messages leave the entire record unchanged', () => {
  send(event.saved, { accepted: false });
  start(event.xpan);
  send(event.grid, { accepted: false });
  send(event.atTarget, { measured: centre, ticket: 0, accepted: false });
  send(event.saved, { accepted: false });
  send(event.restored, { accepted: false });
  send(100, { accepted: false });
});
test('misposition or missing feedback requests return to centre, with no exposure', () => {
  for (const measured of [undefined, [5, 0], [0, -5], [-2147483648, 0], [0, 2147483647]]) {
    start(event.grid);
    send(event.atTarget, { measured });
    assert.equal(state().saved, 0);
    expectAbort();
  }
});
test('failures or cancellation during motion and capture keep the saved-file count', () => {
  for (const failure of [event.cancel, event.fail]) {
    for (const duringExposure of [false, true]) {
      start(event.xpan);
      send(event.atTarget, { measured: centre });
      send(event.saved);
      if (duringExposure) send(event.atTarget, { measured: left });
      send(failure);
      assert.equal(state().saved, 1);
      expectAbort();
    }
  }
});
test('recentering failure blocks a new session until recovery is acknowledged', () => {
  start(event.grid);
  send(event.fail);
  assert.equal(send(event.fail).phase, phase.recovery);
  send(event.grid, { accepted: false });
  send(event.restored, { accepted: false });
  send(event.fail, { accepted: false });
  assert.equal(send(event.cancel).phase, phase.restore);
  expectAbort();
  complete(event.xpan);
});
test('saving the final image does not bypass a failed return to centre', () => {
  start(event.xpan);
  for (const target of poses[event.xpan]) {
    send(event.atTarget, { measured: target });
    send(event.saved);
  }
  assert.equal(state().saved, 3);
  assert.equal(state().phase, phase.restore);
  assert.equal(send(event.fail).phase, phase.recovery);
  send(event.cancel);
  expectAbort();
  assert.equal(state().saved, 3);
});
console.log(`Passed ${calls} MN10300 ABI calls on om-emu ${pin.slice(0, 12)}.`);

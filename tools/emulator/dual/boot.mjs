// E068 1.4, 2.1 and 2.6, from the first instruction of decoded OE block 0 to a scheduled
// user task and the firmware's serial prompt. A separate application probe
// boots with the power-switch wake input and services additional devices.
// The board ROM preceding OE0, lens and physical timing are not modelled.
// References: Ilia/pen-ep-mods issue 97 §2.2 (memory map); the FlashView and
// S-FLASHREAD0 approach of cfu288/om-emu's E101 boot lab. All vectors,
// function offsets, device addresses and test observations below are E068.
import { blockProfile } from './firmware.mjs';
import { paintGlyph } from './lcd.mjs';
import { filmAtlas,filmJob,boundedBitmap } from './film-box.mjs';
import { FILM8 } from '../../../firmware/src/ep1/film-box.mjs';
import { DIV_VALUES, resumeDiv } from './div.mjs';
import { createScpu } from './scpu.mjs';
import { createSwitch } from './boot-keys.mjs';
import { applyFnAssignment } from './fn-assignment.mjs';
import { prepareZoom,zoomKeys } from './zoom-replay.mjs';

const RESET = 0x6f191420;
const FLASH_READ = RESET + 0xa149;
const FLASH_RET = RESET + 0xa277;
const IDLE = RESET + 0xfdb8;
const SYSCALL = 0x6f1a0010;
const APP_LOADER = 0x6f1bb092;
const PRM_GET = 0x6f1c0401;
const LANGUAGE_READY = 0x6f52bcdd;
const LANGUAGE_BUFFER = 0xafe5f100;
// E068 OE1 language headers, flash extents and relocated string tables.
const LANGUAGES = new Map([
  ['ja',    {id:0, code:'JPN', source:0x40841800, length:712480, table:0xaff0a5f0}],
  ['en',    {id:1, code:'ENU', source:0x408ef800, length:207712, table:0xafe8f234}],
  ['zh-CN', {id:5, code:'CHS', source:0x409b8800, length:957344, table:0xaff46274}],
  ['zh-TW', {id:6, code:'CHT', source:0x40aa2400, length:989312, table:0xaff4df60}],
]);
const CALIBRATE_CALL = 0x6f2071e6;
const CALIBRATE_ENTRY = 0x6f20809c;
const GUI_QUEUE = 0x221816d4;
const GUI_RECEIVED = 0x6f34bd23;
const GUI_FILTER = 0x6f390aeb;
const KEY_CALL = 0x6f1c1f59;
const KEY_RETURN = KEY_CALL + 5;
const QUEUE_SEND = 0x6f1a04c5;
const QUEUE_SENT = 0x6f1a04cd;
const WAIT_TOKEN = 0x60240f84;
const STARTUP_WAIT = 0x6f3b9b19;
const TAKE_HALT = 0x6f2150fe;
const CAMERA_HALT = 0x6f28f7e2;
const EXP_HALT = 0x6f565180;
const STARTUP_DEFER = 0x6f34abb4;
const LIVE_POLL = 0x6f3ba22a;
const LIVE_EVENT = 0x6f3ba231;
const LIVE_DISPATCH = 0x6f3d8069;
const LIVE_SELECT_TABLE = 0x6f3ba2b9;
const LIVE_CALL = 0x6f3d80e3;
const CONTROL_ENTRY = 0x6f3c96b3; // screen 321 submitted, the draw call returned 0
const OK_HANDLER = 0x6f3c6dc7;
const FN_HANDLER = 0x6f3b78e1;
const FN_BINDING = 0x6f3b78f7;
const FACE_HANDLER = 0x6f3c8d52;
const FN_174_HANDLER = 0x6f1b4900;
const MENU_EVENT = 0x6f3911bd;
const FN_MENU_RETURN = 0x6f332c13;
const SET_INFO_RETURN = 0x6f34cab1;
const MENU_KEYS = {left:7, right:8, ok:4};
const USB_STATUS = 0x99e01004;
const USB_MASK = 0x99e01008;
const USB_RESET = 0x8000;
const OSD_SUBMIT = 0x6f52de5e;
const OSD_JOB = 0x6f529c93;
const h = x => '0x' + (x >>> 0).toString(16).padStart(8, '0');
const DRAM = 0x10000000;

class Blocked extends Error {}

// The container describes logical flash offsets. Physical NAND geometry and
// spare records are not distributed. Never access a physical card or flash.
function flashRead({mem, cpu}, blocks, headers) {
  const {R, A0, D0, PC} = cpu;
  const raw = R[A0] >>> 0, dst = R[A0 + 1] >>> 0, length = R[D0 + 1] >>> 0;
  // The second-stage loader uses the 0x80 alias for the same OE volume.
  const src = raw >= 0x80000000 && raw < 0x84000000 ? raw - 0x40000000 : raw;
  const offset = dst & (DRAM - 1);
  if (R[D0] !== 0 || src < 0x40000000 || src + length > 0x44000000 ||
      ![6, 10].includes(dst >>> 28) || offset + length > DRAM || length > 0x1000000) {
    throw new Blocked('Unsupported flash transaction ' + h(src) + ' -> ' + h(dst));
  }
  const bytes = new Uint8Array(length).fill(0xff);
  let backed = 0;
  // The fifth block, OM, is not on this volume.
  for (let i = 0; i < 4; i++) {
    let addr = headers[i].readUInt32LE(8);
    for (const part of [headers[i], blocks[i]]) {
      const lo = Math.max(src, addr), hi = Math.min(src + length, addr + part.length);
      if (lo < hi) {
        bytes.set(part.subarray(lo - addr, hi - addr), lo - src);
        backed += hi - lo;
      }
      addr += part.length;
    }
  }
  mem.dbgWrite(dst, bytes);
  R[D0] = 0;
  R[PC] = FLASH_RET; // the firmware's own ret [d2,d3,a2,a3],16 restores the caller
  return {source: h(raw), destination: h(dst), length, backed};
}

// Explicit E068 device windows. Unmodelled fields within these windows
// retain the last register value. No generic unmapped-address fallback.
const WINDOWS = [
  [0x80000400, 0x80000bff], [0x80010020, 0x8001005f],
  [0x8001e000, 0x8001e005], [0x8001e200, 0x8001e20f],
  [0x8001e400, 0x8001e49d], [0x8001fe00, 0x8001fe11],
  [0x98000000, 0x98000007], [0x98400000, 0x98400003],
  [0x98600000, 0x98600053], [0x98a00000, 0x98a00003],
  [0x98c00000, 0x98c00003], [0x98e00000, 0x98e00043],
  [0x99000000, 0x990000ff], [0x99200000, 0x9920005f],
  [0x99600088, 0x9960008f], [0x99800000, 0x9980009b],
  [0x99a00068, 0x99a0006b], [0x99a00110, 0x99a00113],
  [0x99c00000, 0x99c000a7], [0x9a400000, 0x9a40021b],
  [0x9bc00000, 0x9bc0002f], [0x9ce00000, 0x9ce0072b],
];

const APP_WINDOWS = WINDOWS.concat([
  [0x98400004, 0x98400053], [0x98800000, 0x98800053],
  [0x98c00004, 0x98c00053], [0x99400000, 0x99400003],
  // USB device
  [0x99e00028, 0x99e0002b], [0x99e0003c, 0x99e0003f],
  [0x99e01000, 0x99e0100b], [0x99e0101c, 0x99e0101f],
  [0x99e01034, 0x99e01037], [0x9a000000, 0x9a000017],
  [0x9a002000, 0x9a002013], [0x9a002038, 0x9a00205f],
  [0x9a0021c0, 0x9a0021c3], [0x9a200000, 0x9a200007],
  [0x9a200024, 0x9a20002b], [0x9a800004, 0x9a800007],
  [0x9a801004, 0x9a801007],
  // Face detection
  [0x9aa00000, 0x9aa00017], [0x9aa0001c, 0x9aa0001f],
  [0x9aa04004, 0x9aa0401f],
  // Camera sequencer and frame controller
  [0x9ac00000, 0x9ac00003], [0x9ac00008, 0x9ac0004b],
  [0x9ac00050, 0x9ac00073], [0x9ac00100, 0x9ac0012f],
  [0x9ac00144, 0x9ac00157],
  [0x9ac00200, 0x9ac0020b], [0x9ac00214, 0x9ac0022f],
  [0x9ac00240, 0x9ac00247], [0x9ac00300, 0x9ac00303],
  [0x9ac00400, 0x9ac0053f], [0x9ae00000, 0x9ae00003],
  // Image processing and statistics
  [0x9b000000, 0x9b00001b], [0x9b000020, 0x9b00002f],
  [0x9b000040, 0x9b000057], [0x9b00005c, 0x9b000073],
  [0x9b000078, 0x9b00007b], [0x9b000100, 0x9b000113],
  [0x9b000118, 0x9b000137], [0x9b000180, 0x9b00018f],
  [0x9b0001c0, 0x9b0001c3], [0x9b000200, 0x9b00022b],
  [0x9b000248, 0x9b00024b], [0x9b000258, 0x9b00025b],
  [0x9b000260, 0x9b00026b], [0x9b0002a0, 0x9b00030f],
  [0x9b000800, 0x9b0008d7], [0x9b000920, 0x9b0009f7],
  [0x9b200000, 0x9b200023], [0x9b200040, 0x9b200053],
  [0x9b200064, 0x9b20009f], [0x9b200144, 0x9b20014b],
  [0x9b200168, 0x9b20017b], [0x9b200180, 0x9b200193],
  [0x9b200400, 0x9b200407], [0x9b20040c, 0x9b20040f],
  [0x9b400000, 0x9b40006f], [0x9b600000, 0x9b60000f],
  [0x9b600014, 0x9b60002b], [0x9b6000c8, 0x9b6000cb],
  // Picture Mode and ART filters program these registers and a
  // 256-word lookup table. Retain their values without filtering pixels.
  [0x9b600100, 0x9b600123], [0x9b600300, 0x9b60031f], [0x9b600380, 0x9b60039f],
  [0x9b600400, 0x9b600423], [0x9b600428, 0x9b600473],
  [0x9b600600, 0x9b60067f], [0x9b600804, 0x9b60080b],
  [0x9b600814, 0x9b60081b], [0x9b600824, 0x9b60082b],
  [0x9b600834, 0x9b600863], [0x9b600868, 0x9b600893],
  [0x9b600a00, 0x9b600af3], [0x9b601000, 0x9b601043],
  [0x9b601100, 0x9b601123], [0x9b601200, 0x9b601223],
  [0x9b610000, 0x9b6103ff],
  [0x9b614000, 0x9b6149ef],
  // Mechanism, PWM and display
  [0x9b800000, 0x9b80001f], [0x9b800088, 0x9b80008b],
  [0x9b8000a8, 0x9b8000b3], [0x9b8000d8, 0x9b800103],
  [0x9b800254, 0x9b800257], [0x9ba00000, 0x9ba00007],
  [0x9ba00010, 0x9ba0001b], [0x9ba00028, 0x9ba00033],
  [0x9ba00040, 0x9ba0004b], [0x9ba00058, 0x9ba00063],
  [0x9bc00038, 0x9bc0003f], [0x9be00000, 0x9be007ff],
  [0x9be00c00, 0x9be00eff], [0x9c000000, 0x9c000003],
  [0x9c400000, 0x9c400013], [0x9c40004c, 0x9c400083],
  [0x9c400088, 0x9c40008b], [0x9c400094, 0x9c4000ff],
  [0x9c400160, 0x9c400223], [0x9c600000, 0x9c60005b],
  [0x9cc00000, 0x9cc0000f], [0x9cc00018, 0x9cc00027],
  [0x9cc0002c, 0x9cc00053],
]);

function board(cpu, report, trace, app, scpuMode, keyInput) {
  const {S, R, PC} = cpu, regs = new Map();
  const serial = [], recent = [];
  const windows = app ? APP_WINDOWS : WINDOWS;
  // Narrow the hot-path address check to one device bank. Each window
  // stays within a 64 KiB bank, including the small maintenance windows.
  const banks = new Map();
  for (const window of windows) {
    const bank = window[0] >>> 16;
    if (!banks.has(bank)) banks.set(bank, []);
    banks.get(bank).push(window);
  }
  const camera = app && report.usb.mode === 'detached';
  const scpu = scpuMode === 'tx' ? createScpu(report, regs) : null;
  const button = keyInput !== 'firmware' ? createSwitch(report, regs) : null;
  const timerBank = camera || !!button;
  // E068 reads this latch at 0x6f2f82a9, then indexes the wake-source
  // table at 0x6f2dc2d0. The low bit selects the update branch.
  let wake = app ? 2 : 1, level = 0, pending = 0, flashStatus = 0, tx = false;
  let nextAux = 0, nextField = 0, cardIRQ = false, graphicsIRQ = false;
  let sio0Pending = false, sio0Buffered = 0, rx = 0;
  let nextFrame = 0, imageA = 0, imageB = 0;
  S.vectorPage = 0x6f1a0000;
  S.intc = {level: () => level, accepted() {}};
  if (trace) report.mmioTail = recent;
  function observe(op, a, w, v) {
    if (!banks.get(a >>> 16)?.some(([lo, hi]) => lo <= a && a + w - 1 <= hi))
      throw new Blocked('Unmodelled ' + op + ' at ' + h(a));
    if (trace) {
      if (recent.length === 64) recent.shift();
      recent.push({instruction: S.insns, pc: h(R[PC]), op, addr: h(a), width: w, value: h(v)});
    }
  }
  return {
    read(a, w) {
      let v = regs.get(a) ?? 0;
      if ((a >= 0x80000400 && a < 0x80000c00) || (a >= 0x80010020 && a < 0x80010060))
        v = 0xffffffff; // erased maintenance pages and spare area
      else if (a === 0x8001e482) v = flashStatus;
      else if (a === 0x8001e49c) v = flashStatus ? 4 : 0;
      else if (app && a === 0x98600014 && tx) v |= 0x10000;
      else if (app && a === 0x9860001c) v = 1;
      else if (camera && a === 0x9860000c) v = rx;
      else if (camera && a === 0x98600008 && rx) {
        v = 0xff;
        rx--;
        report.sio1Rx++;
      }
      else if (camera && a === 0x9840001c) v = 1;
      else if (camera && a === 0x98400028 && sio0Pending) v |= 0x10000;
      // 0x6f298cab and 0x6f298cd4 write the same free-channel bitmap.
      // The guest uses trailing zeros for the lowest available slot and
      // 31 minus leading zeros for the highest, then clears that bit.
      else if (timerBank && a === 0x9ce00104) v = Math.clz32(regs.get(0x9ce00110));
      else if (timerBank && a === 0x9ce00108) {
        const bits = regs.get(0x9ce00110) | 0;
        v = bits ? 31 - Math.clz32(bits & -bits) : 32;
      }
      // ADC inputs: power and the idle key ladder. See pen-ep-mods
      // docs/specs/issue-42-battery-percentage.md for the 10-bit sample.
      else if (app && a === 0x99800044) v = report.batteryAdc;
      else if (app && a === 0x9980004c) v = 900;
      // 0x6f2984cb samples bit 31 and 0x6f3b5a23 checks event 0x02020400.
      // In the disconnected-board fixture the second key ladder is idle
      // and GPIO 77 is high (0x6f1e7c21 selects device absent).
      else if (camera && a === 0x99c00060) v |= 0x80000000;
      else if (camera && a === 0x99800050) v = 900;
      else if (camera && !scpu && a === 0x9ce00554) v |= 0x10;
      // 0x6f1cbb5e samples channel 0 through 0x6f1c7c6f. With the pin
      // low the guest starts the mechanism and waits for an edge. The
      // high initial level is an assumed rest position, not a measured one.
      else if (camera && a === 0x9b8000b0) {
        if (report.mechanism.mode === 'home') v |= 1;
        report.mechanism.sample = h(v);
      }
      else if (app && a === 0x9ce004c8) v |= 0x10; // OK switch open
      else if (app && a === 0x9a00203c) v |= 0x2000; // peripheral port accepts a command
      else if (a === 0x98e0001c) v = 1; // TX slot free
      else if (a === 0x99c00000) v |= 2; // retained power domain
      else if (a === 0x99c00048) v = wake;
      else if (a === 0x99200050) v = 0x3fffffff - (S.insns & 0x3fffffff);
      else if (a === 0x9a400200 + 4 * level) { v = pending; pending = 0; }
      if (scpu) v = scpu.read(a, v);
      if (button) v = button.read(a, v);
      observe('read', a, w, v);
      return v;
    },
    write(a, v, w) {
      observe('write', a, w, v);
      if (a === 0x8001e440) {
        if (v !== 0 && v !== 0x13 && v !== 0x23) throw new Blocked('Unknown NAND command ' + h(v));
        flashStatus = v === 0x23 ? 0x8000 : 0x8080; // lock / read complete
        report.flashCommands++;
      }
      if (a === 0x8001e482 && v === 0) flashStatus = 0;
      if (app) {
        // An optional, single host reset stimulus. The actual IRQ 85
        // dispatcher disables the mask, clears the cause at 0x6f673402
        // and posts an event to its own task. No host enumeration.
        if (a === USB_MASK) {
          report.usb.mask = h(v);
          if (report.usb.mode === 'reset' && v === 0x8009 && !report.usb.resetRaised) {
            regs.set(USB_STATUS, USB_RESET);
            report.usb.resetRaised = S.insns;
          }
        }
        if (a === USB_STATUS) {
          const status = regs.get(a) ?? 0;
          if (status & v & USB_RESET) report.usb.resetAcknowledged = S.insns;
          v = status & ~v;
        }
        // The stbd task arms SIO0 for a 16-unit exchange after writing
        // its command. Model a peer clock and IRQ only. No camera-side
        // response bytes or inter-task messages are injected.
        if (camera && a === 0x98400018) {
          if (report.sio0.tx.length >= 1024) throw new Blocked('SIO0 capture limit');
          report.sio0.tx.push(v & 255);
          sio0Buffered++;
        }
        if (camera && a === 0x98400028) {
          if (!(v & 1)) sio0Buffered = 0;
          if ((v & 0x80) && (regs.get(0x98400020) !== 16 || !sio0Buffered))
            throw new Blocked('Unsupported SIO0 exchange');
          if (v & 0x80) sio0Pending = true;
          v &= 0xffff;
        }
        if (camera && a === 0x98400050) {
          if (sio0Pending && (v & 0x200)) {
            report.sio0.acknowledgements++;
            sio0Pending = false;
            sio0Buffered = 0;
          }
          v = (regs.get(a) ?? 0) & ~v;
        }
        // 0x6f28c2c4 uploads pairs of words into a 40-entry sequence
        // RAM. The high bytes of 0x9ac00200 are the offset and count.
        // 0x6f28c1b4 starts the sequence. Only the completion edge is
        // modelled, never sensor data or the physical sequencer output.
        if (camera && a === 0x9ac00200 && (v & 1)) {
          const offset = v >>> 24 & 63, count = v >>> 16 & 63;
          if (!count || offset + count > 40) throw new Blocked('Unsupported camera sequence extent');
          for (let i = 2 * offset; i < 2 * (offset + count); i++)
            if (!regs.has(0x9ac00400 + 4 * i)) throw new Blocked('Unwritten camera sequence entry');
          const sequence = report.sequence;
          sequence.starts++;
          if (sequence.commands.length < 8) sequence.commands.push({offset, count});
          if (sequence.mode === 'irq') regs.set(0x9ac00030, (regs.get(0x9ac00030) ?? 0) | 0x10000);
        }
        // Channel 6 is armed by the native live-view zoom transition.
        // Acknowledge its request via IRQ 4, without supplying sensor data.
        if (report.guiQueue?.zoom && (a === 0x9b000104 || a === 0x9b000118)) {
          const history = a === 0x9b000104 ? report.guiQueue.zoom.window : report.guiQueue.zoom.scale;
          if (history.at(-1) !== v && history.length < 64) history.push(v);
        }
        if (camera && a === 0x9ac0012c && (v & 0x10000)) {
          const requests = report.sequence.viewChanges ??= [];
          if (requests.length >= 64) throw new Blocked('View change capture limit');
          requests.push(h(v));
          if (report.sequence.mode === 'irq') {
            if (requests.length === 1) report.standIns.push('simulated view change completion on IRQ 4');
            regs.set(0x9ac00030, (regs.get(0x9ac00030) ?? 0) | 0x40);
          }
        }
        if (camera && a === 0x9ac00030) {
          const status = regs.get(a) ?? 0;
          if (status & v & 0x10000) report.sequence.acknowledgements++;
          v = status & ~v;
        }
        // IRQ 95 dispatches to 0x6f1f3130. The handler acknowledges
        // bit 2 and disables the mask. Track the resulting display base
        // changes independently of the command and glyph decoder.
        if (camera && a === 0x9b600014) {
          const status = regs.get(a) ?? 0;
          if (status & v & 4) report.imaging.acknowledgements++;
          v = status & ~v;
        }
        if (camera && a === 0x9be00028) {
          report.imaging.baseWrites++;
          if (report.imaging.buffers.length < 12)
            report.imaging.buffers.push({address: h(v), instruction: S.insns});
        }
        // The 2.6 Fn binding can start face detection on a 320x240
        // buffer. The virtual sensor supplies no pixels. Complete only
        // the observed job with a zero count, acknowledged by IRQ 97.
        if (camera && a === 0x9aa00004 && v === 1) {
          if (regs.get(0x9aa04014) !== 320 || regs.get(0x9aa04018) !== 240)
            throw new Blocked('Unsupported face detection dimensions');
          regs.set(0x9aa04004, 0);
          regs.set(0x9aa00008, 1);
          if (!report.face) {
            report.face = {jobs: 0, acknowledgements: 0, width: 320, height: 240, detected: 0};
            report.standIns.push('empty face detection result for blank input, IRQ 97');
          }
          report.face.jobs++;
        }
        if (camera && a === 0x9aa00008) {
          const status = regs.get(a) ?? 0;
          if (status & v & 1) report.face.acknowledgements++;
          v = status & ~v;
        }
        // E068 SIO channel 1. The firmware empties its TX FIFO, then
        // acknowledges the completion flag from the IRQ 80 handler.
        // The driver at 0x6f2a20cc drains one RX byte for each byte
        // clocked out, even with an idle-high peer and no payload.
        if (camera && a === 0x98600010) rx = 0;
        if (a === 0x98600018) {
          if (report.sioTx.length >= 8192) throw new Blocked('SIO1 capture limit');
          if (camera) rx++;
          tx = true;
          report.sioTx.push(v & 255);
        }
        if (a === 0x98600050 && (v & 0x100)) tx = false;
        if (a === 0x98600014) v &= 0xffff;
        // Empty SD slot. The controller can issue GO_IDLE_STATE, but no
        // card answers CMD8 or CMD55. Let the real file service handle the
        // timeout and send its own completion back to the GUI thread.
        if (a === 0x9a002000) {
          const command = v & 63;
          if (![0, 8, 55].includes(command)) throw new Blocked('Unsupported SD command ' + command);
          report.sdCommands.push(command);
          if (command === 0) regs.set(0x9a002038, 1);
          else regs.set(0x9a00203c, 0x40);
          cardIRQ = true;
        }
        if (a === 0x9a002038 || a === 0x9a00203c) v &= regs.get(a) ?? 0;
        // 0x6f52af5c handles command completion, then calls the guest's
        // registered callback. Only the ready bit and IRQ are modelled.
        if (a === 0x9cc00008 && v === 3) {
          regs.set(0x9cc00004, 1);
          graphicsIRQ = true;
        }
        if (a === 0x9cc00004 || a === 0x9be00010 || a === 0x9ce000c4 || a === 0x9ce000d8 ||
            a === 0x9b800008 || a === 0x9b000014 || a === 0x9b000010 || a === 0x9b20000c || a === 0x9b20040c)
          v = (regs.get(a) ?? 0) & ~v;
        if (a >= 0x9be00000 && a <= 0x9be007ff) report.display.writes++;
      }
      if (a === 0x98e00018) {
        if (serial.length >= 8192) throw new Blocked('Serial capture limit');
        serial.push(v & 255);
      }
      if (a === 0x99c00048) wake &= ~v;
      if (a === 0x99c000a4) {
        if (v !== 0x20041001) throw new Blocked('Unknown system command ' + h(v));
        v = 0; // synchronous power-domain transfer
      }
      if (a === 0x99800004) v &= ~1; // synchronous peripheral command complete
      if (scpu) v = scpu.write(a, v);
      if (button) v = button.write(a, v);
      regs.set(a, v);
    },
    console: () => String.fromCharCode(...serial),
    register: addr => regs.get(addr) >>> 0,
    interrupt() {
      // Raise at idle or at a nonblocking GUI poll. IRQs 20-22
      // are software-pended. IRQ 65 is timer 0 of the firmware's 5 timers.
      let line = 65;
      const keyIRQ = button?.interrupt(S.insns);
      if (keyIRQ) line = keyIRQ;
      else if (regs.get(0x9ce000f4) & 1) line = 20;
      else if (app && (regs.get(0x9ce000f8) & 1)) line = 21;
      else if (app && (regs.get(0x9ce000fc) & 1)) line = 22;
      else if (app && (regs.get(USB_STATUS) & regs.get(USB_MASK))) line = 85;
      else if (scpu?.interrupt()) line = scpu.interrupt();
      // 0x6f2a468e enables timer 3. Its IRQ stops that timer and arms
      // channel 14 in the auxiliary bank, with its own IRQ and W1C latch.
      else if (camera && (regs.get(0x9920000c) & 0x80) && (regs.get(0x99200058) & 8)) line = 68;
      else if (camera && (regs.get(0x9ce000b8) & 1) && (regs.get(0x9ce000f0) & 1)) {
        regs.set(0x9ce000d8, 1);
        line = 19;
      }
      else if (sio0Pending && (regs.get(0x98400028) & 0x80)) line = 79;
      else if (camera && (regs.get(0x9ac00030) & regs.get(0x9ac00038) & 0x40)) line = 4;
      else if (camera && (regs.get(0x9ac00030) & regs.get(0x9ac00040))) line = 6;
      // All six callbacks share IRQ 3 and the W1C status of IRQ 6.
      // Callback 3 feeds the firmware's frame watchdog at 0x6f28f697.
      else if (camera && report.sequence.frameClock && (regs.get(0x9ac00100) & 1) &&
               (regs.get(0x9ac00034) & 0x3f) && report.interrupts[65] >= nextFrame) {
        nextFrame = report.interrupts[65] + 8;
        regs.set(0x9ac00030, (regs.get(0x9ac00030) ?? 0) | (regs.get(0x9ac00034) & 0x3f));
        line = 3;
        // The guest service at 0x6f271e76 handles both IRQ 7 and 8.
        // Only the second status word and the unmeasured frame edges
        // are simulated here. No sensor measurements are supplied.
        if (report.sequence.imageClock) {
          imageA = regs.get(0x9b00000c) & 0x1ff;
          imageB = regs.get(0x9b200008) & 0x1a;
        }
      }
      else if (imageA) {
        line = 8;
        regs.set(0x9b000014, imageA);
        imageA = 0;
      }
      else if (imageB) {
        line = 9;
        regs.set(0x9b20000c, imageB);
        imageB = 0;
      }
      else if (camera && (regs.get(0x9b60000c) & 4)) {
        regs.set(0x9b600014, 4);
        line = 95;
      }
      else if (camera && (regs.get(0x9aa00008) & regs.get(0x9aa0000c) & 1)) line = 97;
      else if (cardIRQ) { line = 88; cardIRQ = false; }
      else if (graphicsIRQ) { line = 98; graphicsIRQ = false; }
      else if (app && (regs.get(0x9be0000c) & 3) && report.interrupts[65] >= nextField) {
        nextField = report.interrupts[65] + 8;
        line = 13;
        regs.set(0x9be00010, 1 << (report.interrupts[13] & 1));
      }
      else if (tx && (regs.get(0x98600014) & 0x80)) line = 80;
      else if (app && report.interrupts[65] >= nextAux) {
        // 0x6f32aee4 timer table: first ten channels share IRQ 14. Keep
        // the original single-channel approximation for the USB baseline.
        let active = 0;
        const mask = regs.get(0x9ce000dc) | 0;
        for (let i = 0; i < (timerBank ? 10 : 1); ++i)
          if (regs.get(0x9ce00010 + 12 * i)) active |= (1 << i) & mask;
        if (active) {
          nextAux = report.interrupts[65] + 1;
          line = 14;
          regs.set(0x9ce000c4, active);
        }
      }
      if (line === 65 && (!(regs.get(0x99200000) & 0x80) || !regs.get(0x9920001c)))
        throw new Blocked('Idle without an active timer');
      level = Math.log2(regs.get(0x9a400000 + 4 * line));
      if (!Number.isInteger(level) || level > 6 || level < 0)
        throw new Blocked('Unconfigured IRQ ' + line);
      pending = 4 * (line + 1);
      if (!cpu.execInterrupt()) throw new Blocked('IRQ masked at idle');
      report.interrupts[line]++;
    },
  };
}

export async function boot(input = {}) {
  return run(input, false);
}

export async function applicationProbe(input = {}) {
  return run({...input, limit: input.limit ?? 16_000_000}, true);
}

// The first language lookup precedes settings initialization. Wait for the
// guest to load the default Japanese pack, then supply one volatile PRM byte
// at the next lookup. The firmware itself loads and selects the new pack.
function languageProbe({cpu, mem}, report, requested) {
  const {R, S} = cpu;
  const {id, code, source, length, table} = LANGUAGES.get(requested);
  const state = report.language = {requested, id, code, applied:false, loaded:false};
  const prm = 0x85e1, slot = 0x60192114 + 8 * (prm >>> 4);
  const pointer = 0x6018bf14;
  const matches = (a, pack) => mem.ld32(a) === pack.id &&
    mem.ld32(a + 4) === Buffer.from(pack.code + '\0', 'ascii').readUInt32LE();
  return pc => {
    if (pc === PRM_GET && R[0] === prm && !state.applied && mem.ld32(pointer)) {
      const address = mem.ld32(slot + 4), entry = 0x6025c5c4 + 16 * id;
      if (mem.ld32(slot) !== 0x185e1 || address !== 0x601da8fc || mem.ld8(address) !== 0 ||
          (mem.ld32(pointer) >>> 0) !== LANGUAGE_BUFFER || !matches(LANGUAGE_BUFFER, LANGUAGES.get('ja')) ||
          !matches(entry, state) || mem.ld16(entry + 8) !== 1 || mem.ld32(0x6025c53c + 4 * id) !== id)
        throw new Blocked('Unexpected E068 language parameter or directory');
      Object.assign(state, {prm:'0x85e1', address:h(address), previous:mem.ld8(address), instruction:S.insns});
      if (id !== state.previous) {
        mem.st8(address, id);
        report.standIns.push('volatile language setting PRM 0x85e1 = ' + id + ' (' + code + ')');
      }
      state.applied = true;
    }
    if (pc === LANGUAGE_READY && state.applied && !state.loaded) {
      const read = report.flashReads.findLast(r => r.destination === h(LANGUAGE_BUFFER));
      if ((mem.ld32(pointer) >>> 0) !== LANGUAGE_BUFFER || !matches(LANGUAGE_BUFFER, state) ||
          (mem.ld32(LANGUAGE_BUFFER + 16) >>> 0) !== table || mem.ld8(0x601da8fc) !== id ||
          read?.source !== h(source) || read.length !== length || read.backed !== length)
        throw new Blocked('Unexpected E068 language resource load');
      Object.assign(state, {loaded:true, loadedAt:S.insns, source:read.source, length, table:h(table)});
    }
  };
}

// Optional experiment only. The strict run faults while using two zeros
// from the table at 0x601f7118. A separate run can invoke the firmware's
// own table builder early, using its real CALL, RAM parameters and RET.
// The original division and the entire boot path still have to execute.
function primeTable({cpu, it, mem}, report) {
  const {R, SP, PC, S} = cpu;
  const saved = R.slice();
  const started = S.insns;
  const frame = 0x60ee0000;
  const end = CALIBRATE_CALL + 5;
  it.setBreakpoints([end]);
  R[SP] = frame;
  R[PC] = CALIBRATE_CALL;
  const result = it.run();
  if (result === it.RUN_LIMIT) throw new Blocked('Instruction limit during calibration');
  if (result !== it.RUN_BP || (R[PC] >>> 0) !== end || R[SP] !== frame)
    throw new Blocked('Calibration subroutine did not return normally');
  const sample = Array.from({length: 4}, (_, i) => mem.ld16(0x601f71c8 + i * 2));
  if (!sample[0] || !sample[1]) throw new Blocked('No usable calibration table');
  Object.assign(report.calibration, {applied: true, instructions: S.insns - started, sample});
  R.set(saved);
}

// Reconstruct the logical OSD from the guest's draw submissions, before
// the unmodelled graphics accelerator. Never seed any labels or coordinates.
// 0x9be00038 selects a 4-bit plane, 0x9be0003c an indexed 8-bit plane.
// The jobs use a 320x240 grid, although the hardware stride is 960.
function displayProbe({mem, cpu}, devices, out, atlas) {
  const width = 320, height = 240, surfaces = new Map();
  const indexed = 0xaeeee400;
  const planes = [indexed, 0xaef97000, 0xaf03fc00, 0xaf094200, 0xaf0e8800, 0xaf13ce00];
  let lookup;
  for (const addr of planes) surfaces.set(addr, new Uint8Array(width * height));
  out.commands = [];
  out.bitmaps = [];
  out.glyphs = 0;
  const read = mem.ld8;
  const word = address => mem.ld32(address) >>> 0;
  return {
    observe(pc) {
      const a = cpu.R[cpu.A0];
      if (pc === OSD_SUBMIT) {
        if (out.commands.length >= 2048) throw new Blocked('OSD capture limit');
        out.commands.push({command: mem.ld16(a), page: h(word(a + 4)),
          x: mem.ld16(a + 12), y: mem.ld16(a + 14), width: mem.ld16(a + 16),
          height: mem.ld16(a + 18), resource: word(a + 24)});
      }
      if (pc !== OSD_JOB) return;
      const target = word(a + 4), op = mem.ld16(a);
      const w = mem.ld16(a + 34), rows = mem.ld16(a + 36);
      const x = mem.ld16(a + 14), y = mem.ld16(a + 16), pointer = word(a + 20);
      if (op === 3 && !target && !w && !rows && ((pointer >= 0x60000000 && pointer <= 0x60ffff00) || pointer === FILM8.lut)) {
        // The indexed-bitmap job uploads a 256-entry translation table.
        lookup = Uint8Array.from({length:256}, (_,i) => read(pointer+i));
        return;
      }
      if (op === 2) {
        // The battery widget saves and restores a small piece of a page.
        const sx = mem.ld16(a + 30), sy = mem.ld16(a + 32);
        if (!w || !rows || x + w > width || y + rows > height || sx + w > width || sy + rows > height)
          throw new Blocked('OSD copy bounds');
        const src = surfaces.get(pointer);
        if (!src || surfaces.size >= 64) throw new Blocked('Unsupported OSD copy');
        if (!surfaces.has(target)) surfaces.set(target, new Uint8Array(width * height));
        const dst = surfaces.get(target);
        for (let i = 0; i < rows; i++) {
          const offset = (sy + i) * width + sx;
          dst.set(src.subarray(offset, offset + w), (y + i) * width + x);
        }
        return;
      }
      if (!planes.includes(target) || word(a + 8) !== 960)
        throw new Blocked('Unexpected OSD job target or stride');
      if (op === 0 && (w === width && rows === height || w === 960 && rows === 720)) {
        surfaces.set(target, new Uint8Array(width * height));
        return;
      }
      const pixels = surfaces.get(target);
      if (op === 0 && w && rows && x + w <= width && y + rows <= height &&
          pointer < (target === indexed || target === 0xaef97000 ? 256 : 16)) {
        for (let j = 0; j < rows; j++)
          pixels.fill(pointer, (y+j)*width+x, (y+j)*width+x+w);
        return;
      }
      if (op === 1 && (target === indexed || target === 0xaef97000) && mem.ld16(a + 12) === 3 && word(a + 40) === 4) {
        const film = filmJob(atlas, mem, a);
        if (!lookup || !w || !rows || x + w > width || y + rows > height ||
            (!film && (pointer < 0xafc6f920 || pointer + 4 + w * rows > 0xb0000000)) ||
            word(pointer) !== (7 << 24 | (w-1) << 12 | (rows-1)))
          throw new Blocked('Unsupported indexed OSD bitmap');
        const srcRead = film ? boundedBitmap(film, read) : read;
        for (let j = 0; j < rows; j++)
          for (let i = 0; i < w; i++)
            pixels[(y+j)*width+x+i] = lookup[srcRead(pointer+4+j*w+i)];
        if (film) (out.filmBox??=[]).push({role:film.role,mode:film.mode,page:h(target),x,y,pointer:h(pointer)});
        else out.bitmaps.push({pointer:h(pointer), x, y, width:w, height:rows, instruction:cpu.S.insns});
        return;
      }
      const film = filmJob(atlas,mem,a);
      if (!pixels || op !== 1 || word(a + 40) !== 4 || !w || !rows ||
          x + w > width || y + rows > height || (!film && pointer < 0xafc6f920) ||
          pointer + 4 + Math.ceil(w * rows / 2) > 0xb0000000)
        throw new Blocked('Unsupported OSD job');
      // Fixed-width digits occupy a 16-pixel ROM cell, but a submission
      // may copy only 12 pixels. Decode the complete cell before cropping.
      const sourceW = 1 + (read(pointer+1) >> 4) + 16 * read(pointer+2);
      const sourceH = 1 + read(pointer) + 256 * (read(pointer+1) & 15);
      const sx = mem.ld16(a+30), sy = mem.ld16(a+32);
      if (sx+w > sourceW || sy+rows > sourceH || sourceW > width || sourceH > height ||
          pointer+4+Math.ceil(sourceW*sourceH/2) > 0xb0000000)
        throw new Blocked('OSD glyph crop bounds');
      const map = [44,46,48,50].map(offset => mem.ld16(a+offset));
      const palette = map.every(i=>i===255) ? [undefined,1,2,3] :
        map.map(i=>i<16 ? i : undefined);
      try {
        paintGlyph({x:x-sx,y:y-sy,w:sourceW,h:sourceH,pointer}, film?boundedBitmap(film,read):read, palette, (u,v,_w,_h,color) => {
          if (u>=x && u<x+w && v>=y && v<y+rows) pixels[v * width + u] = color;
        });
      } catch (error) {
        throw new Blocked('OSD glyph: ' + error.message);
      }
      out.glyphs++;
      if (film) (out.filmBox??=[]).push({role:film.role,mode:film.mode,page:h(target),x,y,pointer:h(pointer)});
    },
    capture() {
      const reg = devices.register;
      const control = reg(0x9be00020);
      const page = reg(0x9be0003c);
      const bitmap = (control & 1) && [indexed,0xaef97000].includes(page) && out.bitmaps.length;
      const target = bitmap ? page : reg(0x9be00038);
      out.target = h(target);
      out.control = h(control);
      if (control & 4) out.secondary = h(reg(0x9be00034));
      const layers = [];
      if (bitmap) layers.push([page, true]);
      if (control & 2) layers.push([reg(0x9be00038), false]);
      if (control & 4) layers.push([reg(0x9be00034), false]);
      const rgba = new Uint8ClampedArray(width * height * 4);
      for (let p = 3; p < rgba.length; p += 4) rgba[p] = 255;
      out.layers = [];
      for (const [addr, indexedColor] of layers) {
        const pixels = surfaces.get(addr);
        if (!pixels?.some(v => v)) continue;
        const base = indexedColor ? 0x9be00400 : 0x9be00300;
        const palette = Array.from({length: indexedColor ? 256 : 16}, (_, i) => reg(base + 4 * i));
        out.layers.push({address:h(addr), colors:palette.length});
        if (addr === target) out.palette = palette.map(h);
        for (let i = 0; i < pixels.length; i++) {
          const index = pixels[i], p = palette[index];
          if (!indexedColor && !index) continue;
          const y = p & 255, cb = (p >> 8 & 255) - 128, cr = (p >> 16 & 255) - 128;
          const opacity = (p >>> 24 & 15) / 15;
          const offset = 4 * i;
          rgba[offset] = rgba[offset]*(1-opacity) + opacity*(y + 1.402 * cr);
          rgba[offset+1] = rgba[offset+1]*(1-opacity) + opacity*(y - 0.344136 * cb - 0.714136 * cr);
          rgba[offset+2] = rgba[offset+2]*(1-opacity) + opacity*(y + 1.772 * cb);
        }
      }
      if (!out.layers.length) return;
      out.width = width;
      out.height = height;
      out.source = 'Guest OSD commands and palettes. Host composition with estimated layer order, opacity and YCbCr conversion. No sensor pixels.';
      return {width, height, rgba: new Uint8Array(rgba.buffer)};
    },
  };
}

// The 2.6 Fn shortcut swaps screen 39's descriptor while its Picture Mode
// picker is running. Read PRM 0x9481 at menu entry, completed setInfo calls
// and exit. This observer never supplies guest messages or changes registers.
function pictureModeProbe({cpu, mem}, gui, menuKeys) {
  const {R, S} = cpu;
  gui.menuKeys = menuKeys.slice();
  gui.menuSwitches = [];
  gui.menuEvents = [];
  const item = 174, slot = 0x60192114 + 8 * 0x948;
  const read = () => {
    const address = mem.ld32(slot + 4);
    if (mem.ld32(slot) !== 0x19481 || address !== 0x601dc1c4)
      throw new Blocked('Unexpected E068 Picture Mode parameter mapping');
    return mem.ld8(address);
  };
  return {
    observe(pc) {
      if (!gui.events[0]?.followUpHandler) return;
      if (pc === MENU_EVENT && mem.ld16(0x60244c16) === item && mem.ld32(0x6f477c54) === 2) {
        if (!gui.pictureMode) {
          const before = read();
          gui.pictureMode = {item, openedAt:S.insns, before, value:before, open:true, writes:[]};
        }
        const event = gui.menuEvents.find(e => !e.menuLoop && e.received && e.code === h(R[0]));
        if (event) event.menuLoop = h(pc);
      }
      const mode = gui.pictureMode;
      if (!mode?.open) return;
      if (pc === SET_INFO_RETURN && R[2] === item) {
        mode.value = read();
        mode.writes.push({instruction:S.insns, pc:h(pc), value:mode.value});
      }
      if (pc === FN_MENU_RETURN) {
        mode.value = read();
        mode.open = false;
        mode.closedAt = S.insns;
        mode.result = R[0] >>> 0;
      }
    },
    enqueue(value) {
      // Wait for the GPIO edge so the shortcut's own OK cannot be
      // mistaken for the later physical OK, even if OK is requested first.
      const n = gui.menuEvents.length, press = gui.menuSwitches[n >>> 1];
      if (!press || ((n & 1) && press.releaseAt === undefined)) return;
      const code = ((n & 1) ? 0x02010000 : 0x02000000) | MENU_KEYS[press.key];
      if (code !== value) return;
      const event = {key:press.key, code:h(value), call:h(QUEUE_SEND), instruction:S.insns};
      gui.menuEvents.push(event);
      return event;
    },
  };
}

// Baseline sends via the firmware key-posting CALL. GPIO variants run
// the switch scanner too. Both use the guest's TRAPs and event queues.
function keyProbe({cpu, mem, it}, report, version, keyInput, fnAssignment, menuKeys) {
  const {R, PC, SP, S} = cpu;
  const gui = report.guiQueue;
  const code = version === '2.6' ? 13 : 4;
  const keys = gui.zoom ? zoomKeys(gui.zoom) : [0x02000000 | code, 0x02010000 | code];
  gui.key = gui.zoom?.keys[0] ?? (code === 13 ? 'fn' : 'ok');
  gui.input = keyInput;
  gui.events = [];
  const menu = !gui.zoom && version === '2.6' && keyInput === 'late' ? pictureModeProbe({cpu,mem},gui,menuKeys) : null;
  const pending = new Map();
  let saved, buffer, nextTick = 0, zoom, lastDispatch, zoomPress;
  return {
    request() {
      gui.polls++;
      gui.task = h(mem.ld32(mem.ld32(0x60028e70)));
      gui.returnTo = h(GUI_RECEIVED);
      buffer = mem.ld32(R[cpu.A0]);
      gui.size = mem.ld32(R[cpu.A0] + 4) >>> 0;
      gui.timeout = mem.ld32(R[cpu.A0] + 8) >>> 0;
    },
    observe(pc) {
      menu?.observe(pc);
      if (pc === LIVE_POLL && gui.liveAt === undefined) {
        gui.liveAt = S.insns;
        if (gui.zoom) {
          try { zoom=prepareZoom(mem,report); }
          catch (error) { throw new Blocked(error.message); }
        }
        if (fnAssignment !== undefined) {
          try {
            applyFnAssignment({mem, profile: version, report, keyInput, fnAssignment});
          } catch (error) {
            throw new Blocked(error.message);
          }
        }
      }
      if (zoom) {
        if (pc===SET_INFO_RETURN && (R[2]===40 || R[2]===252)) zoom.sample();
        if (pc===LIVE_SELECT_TABLE && R[cpu.A0+3]===0x02000004) zoom.beforeOK(S.insns);
        if (pc===LIVE_DISPATCH) zoom.dispatched();
        if (pc===LIVE_CALL && lastDispatch?.code===h(R[3])) lastDispatch.handler=h(R[cpu.A0+2]);
        const z=gui.zoom;
        if (pc===CONTROL_ENTRY && zoomPress?.handler===h(OK_HANDLER) &&
            mem.ld32(0x6f477c54)===13) z.menus.push('control');
        if (pc===MENU_EVENT && mem.ld16(0x60244c16)===174 && mem.ld32(0x6f477c54)===2 &&
            z.menus.at(-1)!=='pictureMode') z.menus.push('pictureMode');
      }
      if (pc === LIVE_EVENT || pc === LIVE_DISPATCH) {
        const event = gui.events.findLast(e => e.received && !e.dispatch && e.code === h(R[0]));
        if (event && pc === LIVE_EVENT) event.liveLoop = h(pc);
        if (pc===LIVE_DISPATCH) {
          lastDispatch=undefined;
          if(event?.liveLoop) {
            event.dispatch=h(pc);
            if(zoom) {
              lastDispatch=event;
              event.table=h(R[cpu.A0+1]);
              if((R[0]>>>16)===0x0200)zoomPress=event;
            }
          }
        }
      }
      const press = gui.zoom ? zoomPress : gui.events[0];
      if (press?.dispatch) {
        if ((press.code===h(0x02000004) && pc===OK_HANDLER) ||
            (press.code===h(0x0200000d) && pc===FN_HANDLER)) press.handler = h(pc);
        if (press.handler === h(FN_HANDLER) && pc === FN_BINDING) press.binding = R[0] >>> 0;
        if (press.binding === 362 && pc === FACE_HANDLER) press.boundHandler = h(pc);
        if ([174, 175].includes(press.binding) && pc === FN_174_HANDLER) press.boundHandler = h(pc);
        if (press.boundHandler === h(FN_174_HANDLER) && pc === OK_HANDLER) press.followUpHandler = h(pc);
      }
      // With the GPIO fixture the switch scanner, the original key
      // dispatcher and both RTOS queues all run unmodified. Track the
      // sender by task because a context switch can precede its return.
      if (pc === QUEUE_SEND && R[0] === GUI_QUEUE) {
        const a = R[cpu.A0];
        const value = mem.ld32(mem.ld32(a) + 4);
        if (mem.ld32(a + 4) === 12) {
          let event;
          // Fn may itself post an OK. Count only the requested physical
          // switches when a later replay key has that same code.
          const i=gui.events.length, edge=gui.zoom?.switches[i>>>1];
          if (keys[i] === value && (!gui.zoom || (edge && (!(i&1) || edge.releaseAt)))) {
            event = {code: h(value), call: h(pc), instruction: S.insns};
            gui.events.push(event);
          } else event = menu?.enqueue(value);
          if (event) pending.set(mem.ld32(0x60028e70), event);
        }
      }
      if (pc === QUEUE_SENT && pending.size) {
        const task = mem.ld32(0x60028e70), event = pending.get(task);
        if (event && R[0] === 12) event.sent = R[0];
        pending.delete(task);
      }
      if (pc === GUI_FILTER) {
        const event = gui.events.findLast(e => e.code === h(R[0]));
        if (event && event.received && !event.filter) event.filter = h(pc);
      }
      // The GUI can receive a key and discard it while waiting for the
      // camera. The deferred-event classifier returns 0 for these keys.
      if (pc === STARTUP_WAIT) {
        const event = gui.events.find(e => e.received && e.code === h(R[0]));
        if (event) event.startupWait = h(pc);
      }
      if (pc === STARTUP_DEFER && R[0] === 0) {
        const event = gui.events.find(e => e.startupWait && e.code === h(R[2]));
        if (event) event.discardedAt = h(pc);
      }
    },
    sent() {
      if (!saved || R[SP] !== saved[SP] - 32 || R[0] !== 12)
        throw new Blocked('Unexpected firmware key-post return');
      gui.events.at(-1).sent = R[0];
      R.set(saved);
      saved = null;
      it.stepAny();
    },
    returned(devices) {
      if (!buffer || gui.task !== '0x201816d4' || gui.size !== 12)
        throw new Blocked('Unexpected GUI queue frame');
      if (R[0] === 12) {
        const value = h(mem.ld32(buffer + 4));
        const event = gui.events.find(e => !e.received && e.code === value && (keyInput !== 'firmware' || e.sent)) ??
          gui.menuEvents?.find(e => !e.received && e.code === value);
        if (event) event.received = R[0];
      }
      const token = mem.ld32(WAIT_TOKEN) >>> 0;
      gui.waitToken = h(token);
      gui.flags = h(mem.ld16(0x60240f98));
      const n = gui.events.length;
      if (gui.polls >= 2304 && token === 0xf0000000)
        throw new Blocked('GUI polling limit while waiting for completion ' + h(token));
      if (keyInput === 'firmware' && R[0] === -2 && gui.timeout === 0 && gui.polls >= 28 + 8 * n && n < keys.length &&
          mem.ld32(0x601e5a48) === GUI_QUEUE && (n === 0 || gui.events[n - 1].received)) {
        if (!n) report.standIns.push('synthetic key press and release via the firmware key sender');
        gui.events.push({code: h(keys[n]), call: h(KEY_CALL), instruction: S.insns});
        saved = R.slice();
        R[SP] -= 32;
        R[0] = keys[n];
        R[PC] = KEY_CALL;
        return;
      }
      // This thread can spin on a zero timeout without ever entering idle.
      if (R[0] === -2 && !gui.timeout && S.insns >= nextTick) {
        nextTick = S.insns + 16_000;
        devices.interrupt();
      } else it.stepAny();
    },
  };
}

function run({blocks, headers, core, version, limit = 8_000_000, trace = false, language,
  calibration = 'none', batteryAdc = 0, divResult, usb = 'attached', scpu, keyInput = 'firmware',
  mechanism = 'home', sequence = 'irq', frameClock = true, imageClock = true, fnAssignment, menuKeys = [], zoom}, app) {
  const report = {
    scope: 'E068 reset to scheduled user process and serial console, not GUI or shooting',
    standIns: ['logical flash reader', 'erased settings and NAND service area', 'register storage',
      'power-on inputs', 'synchronous peripherals', 'serial TX', 'instruction clock and idle interrupts'],
    checkpoints: [], flashReads: [], flashCommands: 0, syscalls: 0, interrupts: {20: 0, 65: 0},
  };
  if (app) {
    report.scope = 'E068 application boot probe from reset through the second-stage loader';
    report.batteryAdc = batteryAdc;
    report.standIns.push('wake input 2', 'battery and key ADC', 'channel 1 synchronous serial TX', 'application register storage',
      'empty SD slot', 'synchronous graphics completion', 'approximate auxiliary timer and display fields');
    Object.assign(report.interrupts, {13: 0, 14: 0, 21: 0, 22: 0, 80: 0, 85: 0, 88: 0, 98: 0});
    report.usb = {mode: usb, mask: h(0)};
    if (usb === 'detached') {
      report.standIns.push('USB detached, second key ladder idle',
        'simulated SIO0 peer clock and IRQ', 'timer 3 and auxiliary channels 0-9 and 14 with approximate timing');
      if (!scpu) report.standIns.push('bc_scpu CS held high (GPIO 77)');
      report.sio0 = {tx: [], acknowledgements: 0};
      report.sio1Rx = 0;
      report.standIns.push('SIO1 full-duplex clocks with idle-high RX');
      report.imaging = {acknowledgements: 0, baseWrites: 0, buffers: []};
      report.standIns.push('image command completion via IRQ 95, no image generation');
      report.mechanism = {mode: mechanism};
      report.sequence = {mode: sequence, frameClock, imageClock: frameClock && imageClock,
        starts: 0, acknowledgements: 0, commands: []};
      if (frameClock) report.standIns.push('synthetic frame timing, shared IRQ 3');
      if (frameClock && imageClock) report.standIns.push('simulated image processing IRQs 8 and 9');
      report.standIns.push(sequence === 'irq' ? 'camera sequencer IRQ 6, no sensor data' :
        'camera sequencer without completion');
      report.standIns.push(mechanism === 'home' ? 'assumed mechanism at rest (0x9b8000b0 bit 0 high)' :
        'mechanism input held low, no movement or IRQ 2');
      Object.assign(report.interrupts, {3: 0, 4: 0, 6: 0, 8: 0, 9: 0, 19: 0, 68: 0, 79: 0, 95: 0, 97: 0});
    }
    if (scpu === 'tx') {
      report.standIns.push('bc_scpu simulated SIO3 TX and RDY signal, no RX response');
      Object.assign(report.interrupts, {53: 0, 75: 0});
    }
    if (keyInput !== 'firmware') {
      report.standIns.push('simulated switch levels, ADC and edge interrupt');
      if (keyInput === 'late') report.standIns.push('key 0x100 released (0x99c0005c bit 31 high)');
      Object.assign(report.interrupts, {51: 0, 58: 0});
    }
    if (usb === 'reset') report.standIns.push('single simulated USB host reset');
    report.sdCommands = [];
    report.display = {writes: 0};
    report.sioTx = [];
    report.calibration = {mode: calibration, applied: false, entry: h(CALIBRATE_ENTRY)};
    report.guiQueue = {address: h(GUI_QUEUE), polls: 0};
  }
  const reject = reason => ({...report, status: 'blocked', reason, instructions: 0, console: ''});
  if (!Number.isSafeInteger(limit) || limit < 1) return reject('Expected a positive instruction limit');
  if (language !== undefined && (!app || !LANGUAGES.has(language))) return reject('Unsupported language fixture');
  if (!Number.isInteger(batteryAdc) || batteryAdc < 0 || batteryAdc > 1023)
    return reject('Expected a 10-bit battery ADC sample');
  if (!['attached', 'detached', 'reset'].includes(usb)) return reject('Unsupported USB fixture');
  if (!['home', 'low'].includes(mechanism)) return reject('Unsupported mechanism input');
  if (!['irq', 'silent'].includes(sequence)) return reject('Unsupported camera sequence fixture');
  if (typeof frameClock !== 'boolean') return reject('Expected a boolean frame clock setting');
  if (typeof imageClock !== 'boolean') return reject('Expected a boolean image clock setting');
  if (scpu !== undefined && (!app || scpu !== 'tx')) return reject('Unsupported SCPU fixture');
  if (keyInput !== 'firmware' && !(app && ['gpio', 'late'].includes(keyInput))) return reject('Unsupported key input');
  if (fnAssignment !== undefined && (![174, 175].includes(fnAssignment) || keyInput !== 'late' || usb !== 'detached'))
    return reject('Fn assignment requires the detached late-key fixture and value 174 or 175');
  if (!Array.isArray(menuKeys) || (menuKeys.length && ![174, 175].includes(fnAssignment)) ||
      !Array.from(menuKeys).every((key,i) => typeof key === 'string' && Object.hasOwn(MENU_KEYS,key) &&
        (key !== 'ok' || i === menuKeys.length - 1)))
    return reject('Menu keys require Fn assignment 174 or 175, left or right, and optional final OK');
  if (calibration !== 'none' && !(app && calibration === 'firmware'))
    return reject('Unsupported calibration fixture');
  if (divResult !== undefined && (!app || calibration !== 'none' || !DIV_VALUES.includes(divResult)))
    return reject('Invalid or conflicting DIV experiment');
  if (version !== undefined && !['1.4', '2.1', '2.6'].includes(version)) return reject('Unsupported E068 build');
  if (![0, 1, 2, 3].every(i => blocks?.[i] instanceof Uint8Array && Buffer.isBuffer(headers?.[i]) &&
      headers[i].length === 32 && headers[i].readUInt32LE(12) === blocks[i].length) ||
      headers[0].readUInt32LE(8) !== 0x40060000 || blocks[0].length !== 5373888)
    return reject('Missing or invalid E068 flash blocks or headers');
  const profile = blockProfile(blocks);
  if (!profile || (version && profile !== version)) return reject('Unrecognised or mismatched E068 blocks');
  if (fnAssignment !== undefined && profile !== '2.6') return reject('Fn assignment requires E068 2.6');
  if (zoom !== undefined) {
    if (!zoom || keyInput!=='late' || usb!=='detached' || profile!=='2.6' ||
        fnAssignment!==undefined || !zoomKeys(zoom)) return reject('Invalid E068 zoom replay');
    report.guiQueue.zoom = {keys:zoom.keys.slice(),assign:zoom.assign,ratio:zoom.ratio,
      assist:zoom.assist??false,switches:[],scale:[],window:[],views:[],menus:[]};
  }
  if (!core?.mem || !core.cpu || !core.it) return reject('Missing OM-Emu core');
  const {mem, cpu, it} = core;
  const {R, PC, SP, S} = cpu;
  mem.initMemory(DRAM);
  it.resetInterp();
  cpu.resetCpu(limit);
  const devices = board(cpu, report, trace, app, scpu, keyInput);
  mem.setStub(devices);
  for (const base of [0x60000000, 0xa0000000])
    mem.addRegion({base, size: DRAM, kind: mem.K_RAM, off: mem.DRAM_OFF});
  mem.addRegion({base: 0, size: 0x10000, kind: mem.K_RAM, off: 0});
  mem.addRegion({base: 0x47000000, size: 0x10000, kind: mem.K_RAM, off: 0x10000});
  // Only the reset stub and initial data are resident. The original code
  // requests the rest through FLASH_READ, including the kernel vectors.
  mem.dbgWrite(RESET, blocks[0].subarray(0, 0xebe0));
  R[PC] = RESET;
  R[SP] = 0x60ff0000;
  const points = new Map([[RESET, 'reset'], [RESET + 0x171, 'flash-init-return'],
    [RESET + 0xee59, 'kernel-entry'], [RESET + 0x10249, 'scheduler-init'],
    [RESET + 0xee1b, 'initial-task'], [RESET + 0xfdb8, 'idle']]);
  if (app) {
    points.set(APP_LOADER, 'application-loader');
    points.set(0x6f52072e, 'application-init');
    points.set(0x6f52f7c9, 'parameter-init');
    points.set(0x6f207817, 'parameter-division');
    // Capture the ordinary caller's first return. primeTable stops at
    // this address before execution, on its separate stack.
    points.set(CALIBRATE_CALL + 5, 'calibration-return');
    points.set(GUI_RECEIVED, 'gui-queue-return');
    points.set(0x6f3a63d6, 'usb-pc-idle');
    points.set(0x6f6299ac, 'tpc-diagnostic');
    points.set(0x6f6733d3, 'usb-interrupt');
    points.set(STARTUP_WAIT, 'camera-startup-wait');
    points.set(0x6f1e7c32, 'bc-scpu-cs-error-8221');
    points.set(0x6f2119f4, 'camera-ramp-callback');
    points.set(0x6f211ede, 'camera-command-wait');
    points.set(0x6f3b9af1, 'camera-startup-resumed');
    points.set(0x6f28b514, 'camera-sequence-irq');
    points.set(0x6f28f697, 'camera-frame-callback');
    points.set(0x6f56502d, 'exp-completion-callback');
    points.set(0x6f1f3130, 'image-completion-irq');
    points.set(0x6f56c396, 'face-detection-irq');
    points.set(OSD_SUBMIT, 'osd-submit');
    points.set(OSD_JOB, 'osd-job');
    if (calibration === 'firmware') points.set(CALIBRATE_ENTRY, 'calibration-fixture');
  }
  function checkpoint(pc) {
    if (points.has(pc)) {
      if (pc === CALIBRATE_CALL + 5 && R[SP] !== 0x60ee0000) {
        report.calibration.observed = {
          instruction: S.insns, task: h(mem.ld32(mem.ld32(0x60028e70))),
          sample: Array.from({length:4}, (_,i) => mem.ld16(0x601f71c8 + i*2)),
        };
      }
      report.checkpoints.push({name: points.get(pc), pc: h(pc), instruction: S.insns});
      points.delete(pc);
    }
  }
  const keys = app ? keyProbe(core, report, profile, keyInput, fnAssignment, menuKeys) : null;
  const display = app ? displayProbe(core, devices, report.display, filmAtlas(blocks[0])) : null;
  const locale = language === undefined ? null : languageProbe(core, report, language);
  const probes = [...points.keys()];
  if (locale) probes.push(PRM_GET, LANGUAGE_READY);
  if (app) probes.push(GUI_FILTER, STARTUP_DEFER, LIVE_POLL, LIVE_EVENT, LIVE_DISPATCH);
  if (app && keyInput === 'late') probes.push(OK_HANDLER, FN_HANDLER, FN_BINDING, FACE_HANDLER, FN_174_HANDLER);
  if (zoom) probes.push(LIVE_SELECT_TABLE,LIVE_CALL,CONTROL_ENTRY);
  if (profile === '2.6' && keyInput === 'late') probes.push(MENU_EVENT, FN_MENU_RETURN, SET_INFO_RETURN);
  if (app && keyInput !== 'firmware') probes.push(QUEUE_SEND, QUEUE_SENT);
  it.setProbes(probes, pc => {
    checkpoint(pc);
    locale?.(pc);
    keys?.observe(pc);
    display?.observe(pc);
  });
  const stops = [FLASH_READ, IDLE];
  const halts = new Map([[TAKE_HALT, 'take'], [CAMERA_HALT, 'camera'], [EXP_HALT, 'exp']]);
  if (app) stops.push(GUI_RECEIVED, ...halts.keys());
  it.setBreakpoints(calibration === 'firmware' ? [...stops, APP_LOADER] : stops);
  function finish(status, reason) {
    if (app && report.checkpoints.some(p => p.name === 'camera-startup-wait')) {
      // 0x60240f84 is the current message token. These two separate
      // words determine whether the camera-startup loop can return.
      report.guiQueue.startupTokens = [0x60243e8c, 0x60243e90].map(a => h(mem.ld32(a)));
    }
    const overlay = display?.capture();
    if (overlay) report.overlay = overlay;
    return {...report, status, reason, instructions: S.insns, pc: h(R[PC]), console: devices.console()};
  }
  try {
    for (;;) {
      const rc = it.run();
      const pc = R[PC] >>> 0;
      if (rc === it.RUN_LIMIT || S.insns >= limit) return finish('blocked', 'Instruction limit');
      if (rc === it.RUN_BP && halts.has(pc)) {
        // These known fatal self-loops have the same opcode. Verify
        // the opcode and actually execute one branch before stopping.
        if (mem.ld16(pc) !== 0x00ca) throw new Blocked('Unexpected code at ' + h(pc));
        it.stepAny();
        if (R[PC] !== pc) throw new Blocked('Unexpected branch destination');
        report.halt = {pc: h(pc), opcode: 'ca 00', instruction: 'bra ' + h(pc),
          task: h(mem.ld32(mem.ld32(0x60028e70))), at: S.insns};
        const task = halts.get(pc);
        return finish('blocked', 'Guest ' + task + ' task entered a self-loop at ' + h(pc));
      } else if (rc === it.RUN_BP && pc === APP_LOADER) {
        checkpoint(pc);
        report.standIns.push('early call to firmware calibration routine on a separate stack');
        primeTable(core, report);
        it.setBreakpoints(stops);
      } else if (rc === it.RUN_BP && pc === GUI_RECEIVED) {
        checkpoint(pc);
        keys.returned(devices);
        if (R[PC] === KEY_CALL) it.setBreakpoints([...stops, KEY_RETURN]);
      } else if (rc === it.RUN_BP && pc === KEY_RETURN) {
        it.setBreakpoints(stops);
        keys.sent();
      } else if (rc === it.RUN_BP && pc === FLASH_READ) {
        if (report.flashReads.length >= 256) return finish('blocked', 'Flash read limit');
        report.flashReads.push(flashRead(core, blocks, headers));
      } else if (rc === it.RUN_BP && pc === IDLE) {
        checkpoint(pc);
        const out = devices.console().replaceAll('\r', '');
        if (!app && out.endsWith(':-) ')) {
          const ok = !points.size && report.interrupts[65] > 0 && report.interrupts[20] > 0 &&
            report.syscalls && report.flashReads[0]?.backed === 0x1aa000 &&
            /K\.R\.[\s\S]*Hello DC7's System[\s\S]*\nUsr\nproc\nuS2\nprm\n[\s\S]*Ns\nNr\n/.test(out) &&
            !/error:|panic|assert/i.test(out);
          return ok ? finish('passed', 'Kernel scheduled Usr and reached the serial prompt') :
            finish('failed', 'Unexpected startup transcript or missing checkpoint');
        }
        // A full revolution through all twelve modes and an OK press
        // need over 9000 IRQs. Keep the shorter boot budgets unchanged.
        const irqBudget = zoom || menuKeys.length ? 16384 : app && usb === 'detached' ? 8192 : 1024;
        if (Object.values(report.interrupts).reduce((sum, n) => sum + n, 0) >= irqBudget)
          return finish('blocked', 'Idle interrupt limit');
        devices.interrupt();
      } else if (rc === it.RUN_FAULT && S.fault.code === 1 && pc >= RESET + 0x15724 &&
                 pc <= RESET + 0x15738 && mem.ld8(pc) === 0xf0 && mem.ld8(pc + 1) === 0xfe) {
        // The pinned core lacks TRAP. E068's vector reads the return PC
        // from (sp), collects PSW itself, dispatches d0 and issues RTI.
        // Run that real dispatcher rather than fabricating system calls.
        if (app && R[0] === 0x23 && R[1] === GUI_QUEUE && mem.ld32(R[SP] + 12) === GUI_RECEIVED)
          keys.request();
        mem.st32(R[SP], pc + 2);
        R[PC] = SYSCALL;
        R[cpu.FAULT] = R[cpu.UNDEF] = 0;
        S.fault = null;
        report.syscalls++;
      } else if (rc === it.RUN_FAULT) {
        if (app && !report.division && divResult !== undefined) {
          const division = resumeDiv(core, divResult);
          if (division) {
            report.division = division;
            report.standIns.push('MN10300 DIV overflow with assumed quotient and remainder');
            continue;
          }
        }
        const {code, addr} = S.fault;
        if (pc === 0x6f207817 && code === 6 && R[cpu.D0 + 1] === 0) {
          report.fault = {code, operation: 'div d1,d0', d0: h(R[cpu.D0]), d1: h(R[cpu.D0 + 1])};
          return finish('blocked', 'Guest division by zero at ' + h(pc));
        }
        return finish('blocked', 'CPU fault ' + code + ' at ' + h(addr));
      } else return finish('blocked', 'Unexpected interpreter stop ' + rc);
    }
  } catch (error) {
    if (error instanceof Blocked) return finish('blocked', error.message);
    throw error;
  } finally {
    it.setBreakpoints([]);
    it.setProbes([], null);
    mem.setStub(null);
  }
}

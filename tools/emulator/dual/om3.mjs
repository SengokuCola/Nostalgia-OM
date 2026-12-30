// One E147 Player per worker. The caller checks the external om-emu checkout
// and its camera-fidelity overlay before starting this process.
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync, statSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { deflateSync, inflateSync } from 'node:zlib';
import { sha256 } from './firmware.mjs';

const STOCK = '5e8d376e9111a44ac0352f26030d7c1b17026d42c45f3600cfa02a0e8c5b7d59';
const MAIN_SIZE = 33554368;

function readImage(image) {
  if (!image) throw Error('Provide a decoded OM-3 main.bin or set OM3_MAIN');
  const stat = statSync(image);
  if (!stat.isFile() || stat.size !== MAIN_SIZE) throw Error('Expected a decoded E147 main image');
  const bytes = readFileSync(image);
  const hash = sha256(bytes);
  if (hash === STOCK) return { bytes, hash, version: '1.1' };
  const build = JSON.parse(readFileSync(resolve(dirname(image), 'build.json'), 'utf8'));
  if (bytes.length !== MAIN_SIZE || build.main_sha256 !== hash) throw Error('E147 build.json main_sha256 mismatch');
  // Match tests/emu_test.py's lg_wk task for builds with the debug logger.
  // Never add arbitrary unmodelled tasks encountered during boot.
  const elf = resolve(dirname(image), 'p.elf');
  let logger = null;
  if (existsSync(elf)) {
    const nm = process.env.OM3_TOOLCHAIN && resolve(process.env.OM3_TOOLCHAIN, 'binutils/nm-new');
    const symbols = execFileSync(nm && existsSync(nm) ? nm : 'nm', ['--defined-only', elf], { encoding: 'utf8' });
    const match = /^([a-fA-F0-9]+) [tT] lg_wk$/m.exec(symbols);
    if (match) {
      const address = parseInt(match[1], 16);
      if (address < 0x60021020 || address >= 0x60021020 + MAIN_SIZE) throw Error('Invalid lg_wk address');
      logger = address - 0x10021020;
    }
  }
  return { bytes, hash, version: '1.1 + custom', logger };
}

// Never report a partial or stale frame as a successful screen capture. An
// unwritten palette entry is the same explicit exception as PlaySession.frame.
export function checkTft(comp) {
  const { width, height } = comp.header;
  const errors = comp.errors.filter(e => e.name !== 'PAL_UNWRITTEN');
  const unsupported = Object.entries(comp.planes)
    .filter(([, plane]) => !['drawn', 'not drawn (PLANC 0)'].includes(plane.result))
    .map(([name, plane]) => name + '=' + plane.result);
  if (comp.status !== 'NONE' || errors.length || unsupported.length || comp.error_total > comp.errors.length) {
    const detail = [...unsupported, ...errors.map(e => e.name)];
    throw Error('E147 TFT composite unavailable (' + [comp.status, ...new Set(detail)].join(', ') + ')');
  }
  if (!width || !height || comp.raw.length !== width * height * 4) throw Error('Invalid E147 TFT frame');
}

function capture(session, toRgb) {
  const { lab } = session;
  session.scene_frame();
  session.a15_apply('tft');
  const comp = lab.compose('tft', true, true);
  checkTft(comp);
  const { width, height } = comp.header;
  // Raw VSC words are Y,Cb,Cr,padding. Convert with the player's BT.601
  // implementation rather than exposing packed YCbCr as screen RGB.
  const rgba = new Uint8Array(width * height * 4);
  let p = 0;
  for (const row of toRgb(comp.raw, width)) {
    for (let i = 0; i < row.length; i += 3) {
      rgba[p++] = row[i]; rgba[p++] = row[i + 1]; rgba[p++] = row[i + 2]; rgba[p++] = 255;
    }
  }
  const state = lab.state();
  return {
    gui: String(lab.state_names.get(state) ?? state), state, width, height, rgba,
    display: 'tft', vscFrame: comp.header.frame, planes: comp.planes,
    assumed: comp.header.assumed, paletteWarnings: comp.header.pal_unwritten,
    scene: 'synthetic', cardMounted: session.storage?.mounted ?? false,
  };
}

export async function createOm3({ image = process.env.OM3_MAIN, card } = {}) {
  const { bytes, hash, version, logger } = readImage(image);
  if (process.env.OM_EMU_MODEL !== 'E147') throw Error('OM_EMU_MODEL must be E147');
  if (!process.env.OM3_EMU) throw Error('Set OM3_EMU to the pinned emu directory');
  const load = path => import(pathToFileURL(resolve(process.env.OM3_EMU, path)));
  const { expandImage } = await load('src/fw/expand.mjs');
  const { loadBlock } = await load('bin/run.mjs');
  const { Player } = await load('src/lab/player.mjs');
  const { PLAYER_PARSER } = await load('scenarios/session_replay.mjs');
  const { cardFromImage, memoryCard } = await load('src/lab/sdcard.mjs');
  const { BY_ID } = await load('src/lab/play.mjs');
  const { ycc_rows_to_rgb } = await load('src/lab/display.mjs');
  if (logger != null) {
    const { CA_TASK_ENTRIES } = await load('src/lab/camapp.mjs');
    if (!CA_TASK_ENTRIES.includes(logger)) CA_TASK_ENTRIES.push(logger);
  }
  const slot = memoryCard();
  if (card) slot.save(cardFromImage(new Uint8Array(readFileSync(card))));
  const player = new Player({
    ...PLAYER_PARSER, lang: process.env.OM3_LANGUAGE || 'en', no_browser: true,
    idle: 'off', a15: 'on', out: '<out>', no_wait_on_error: true, device: 'tft',
  }, {
    rom: expandImage(new Uint8Array(bytes)), resBlock: loadBlock(), createHash, card: slot,
    deflate: (b, level) => new Uint8Array(deflateSync(b, { level })),
    inflate: b => new Uint8Array(inflateSync(b)), wallClock: () => performance.now() / 1000,
  });
  player.open_session();
  const s = player.session;
  const idle = ms => s.idle_slice(s.lab.lab_time() + ms * 1e6);
  idle(1500);
  function step(key) {
    const dial = /^(main|sub)([+-][1-9])$/.exec(key);
    if (dial) {
      s.dial_input(dial[1], Number(dial[2]));
      s.camapp.pump();
    } else if (key !== 'start' && key !== 'wait') {
      const button = BY_ID.get(key);
      if (!button || !['key', 'shutter', 'fwkey'].includes(button.kind) || button.status === 'not-wired') {
        throw Error('Unsupported E147 button ' + key);
      }
      s.key(key, 'down');
      s.camapp.pump();
      idle(150);
      s.key(key, 'up');
      s.camapp.pump();
    }
    if (key !== 'start') idle(1200);
    return capture(s, ycc_rows_to_rgb);
  }
  return { hash, version, step };
}

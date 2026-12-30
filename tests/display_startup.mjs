// Run the assembled E147 display hooks at the boundaries between GUI and DISPLAY.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {crc32} from 'node:zlib';

const [emu, build, symbols] = process.argv.slice(2);
const {DisplayLab} = await import(emu + '/src/lab/display.mjs');
const {labEnv} = await import(emu + '/checks/lib/env.mjs');
const {expandImage} = await import(emu + '/src/fw/expand.mjs');
const {IMAGE_BASE} = await import(emu + '/src/fw/model.mjs');
const sy = JSON.parse(readFileSync(symbols));
// A full 900 x 600 panel unpack needs more instructions than a single widget.
class PanelLab extends DisplayLab { static INSN_LIMIT = 100000000; }
const lab = new PanelLab(labEnv({rom: expandImage(readFileSync(build + '/main.bin'))}));
const pc = addr => addr - IMAGE_BASE + 0x50000000;
const put = (name, value) => lab.sim.word(sy[name], value);
const mode = value => lab.sim.write(sy.UI_PSW, Uint8Array.of(value));
// Use the stock setter so the device model observes the clock transition.
const vsc = (ch, offset, value) => lab.call(pc(0x60211e1c), {d0: ch, d1: offset / 4, a0: value}, null, [0x80, 4]);
const stop = (...names) => new Set(names.map(name => sy[name]));
function check(name, test) {
  try {
    test();
    console.log('PASS', name);
  } catch (e) {
    console.error(name, e.message.split('\n')[0], e.code === 'ERR_ASSERTION' ? [e.actual, e.expected] : '');
    process.exitCode = 1;
  }
}

try {
  lab.start();
  check('theme menu has only standard and classic', () => {
    assert.equal(sy.cp_theme_vals_end - sy.cp_theme_vals, 2 * 12);
  });
  check('early GUI message stays in stock', () => {
    put('SEC_READY', 0x1f);
    put('SECBITS', 0x3ff);
    put('MS_A', 0xf000);
    const r = lab.call(pc(sy.fb_gui_clock), {d0: 1}, null, [0xf0, 76], 10000,
      stop('lg_mkw', 'ui_hud_gui_poll', 'fb_gui_message'));
    assert.equal(r.pc, sy.fb_gui_message);
    assert.equal(r.d0, 1);
  });
  put('SEC_READY', 0x3ff);
  put('SECBITS', 0x3ff);
  put('MS_A', 0xf000);
  put('lg_tid', 1); // The background card worker is already running.
  put('LG_GUI', 0x0801);
  mode(2);
  for (const theme of [0, 1]) {
    put('MF_CFG_THEME', theme);
    check('shooting GUI timer before S1, theme ' + theme, () => {
      const r = lab.call(pc(sy.fb_gui_clock), {d0: 1}, null, [0xf0, 76], 10000,
        stop('fs_arm_ready', 'fb_pages_init', 'fb_gui_message'));
      assert.equal(r.pc, sy.fb_gui_message);
      assert.equal(lab.sim.u32(sy.FS_ON), 0);
      const info = lab.call(pc(sy.ui_hud_event), {d0: 0x100002e}, null, [0xf0, 32]);
      assert.equal(info.d0, 0, 'stock INFO intercepted before the HUD was armed');
    });
  }

  put('MF_CFG_THEME', 0);
  put('FS_ON', 1);
  for (const [tft, evf, mask] of [[0x37, 0, 2], [0, 0x37, 1], [0, 0, 1], [0x37, 0x0f, 2]]) {
    vsc(2, 0x60, tft);
    vsc(1, 0x60, evf);
    check('late DISPLAY callback ' + [tft, evf, mask], () => {
      const r = lab.call(pc(sy.fs_tick), {d0: mask}, null, [0xf0, 48], 10000,
        stop('fs_tick_out', 'ui_hud_tick', 'LOCK', 'fs_diag_capture'));
      assert.equal(r.pc, sy.fs_tick_out);
    });
  }
  check('active TFT still reaches the HUD', () => {
    const r = lab.call(pc(sy.fs_tick), {d0: 1}, null, [0xf0, 48], 10000,
      stop('fs_tick_out', 'ui_hud_tick'));
    assert.equal(r.pc, sy.ui_hud_tick);
  });

  const owner = lab.alloc(new Uint8Array(120), 16);
  const desc = lab.alloc(new Uint8Array(224), 16);
  vsc(1, 0x60, 0);
  lab.sim.word(owner, 1);
  lab.sim.word(owner + 4, 1);
  check('release and refuse stopped EVF', () => {
    const overlay = a1 => lab.call(pc(sy.overlay_native), {d0: 1, a0: owner, a1}, null, [0xf0, 40]);
    assert.equal(overlay(0).d0, 2);
    assert.equal(lab.sim.u32(owner), 0);
    assert.equal(overlay(desc).d0, 1);
    assert.equal(lab.sim.u32(0x9bb88060), 0);
  });

  // The first stock commit can precede the GUI poll that detaches the old HUD.
  vsc(2, 0x420, 900);
  put('HUD_ACTIVE_MODE', 1);
  put('HUD_PAINTED_CH', 2);
  put('RIM_CH', 2);
  put('RIM_DMA', 0x0a100000);
  lab.sim.word(desc + 24, 0xa2000000);
  const commits = [[0x0103, 2, true], [0x0105, 2, true], [0x0801, 1, true], [0x0801, 2, false]];
  if (sy.A53_PROG) {
    // Only the matching RecView may keep an active darkroom overlay.
    commits.push([0x0401, 2, false, 0x0402], [0x0103, 2, true, 0x0402]);
  }
  for (const [gui, sw, stock, review = 0] of commits) {
    put('FB_OSD_CHANNEL', 2);
    if (sy.A53_PROG) put('A53_PROG', Number(review !== 0));
    put('CC_REVIEW', review);
    put('LG_GUI', gui);
    mode(sw);
    check('OSD commit ' + [gui, sw, review], () => {
      const adr = lab.call(pc(0x60210f94), {d0: 2, a0: desc}, null, [0xf0, 28], 10000,
        stop('vsc_osd_adr_back', 'vsc_osd_adr_skip'));
      assert.equal(adr.pc, stock ? sy.vsc_osd_adr_back : sy.vsc_osd_adr_skip);
      if (stock) assert.equal(adr.d2, 0xa2000000);
    });
    check('DMA enable ' + [gui, sw, review], () => {
      const dma = lab.call(pc(0x6020e7ff), {d0: 2, d1: 0x37}, null, [0xc0, 12], 10000,
        stop('vsc_dma_stock_cont', 'fb_rim_mask'));
      assert.equal(dma.pc, stock ? sy.vsc_dma_stock_cont : sy.fb_rim_mask);
      assert.equal(dma.d1, 0x37);
      assert.equal(lab.sim.u32(sy.FB_OSD_CHANNEL), stock ? 0 : 2);
    });
  }
  if (sy.A53_PROG) put('A53_PROG', 0);
  put('CC_REVIEW', 0);

  // Run the complete commit and later GUI poll, in both possible orders.
  // The shooting overlay saved four plane bits. MENU wants just OSD1.
  const prepareMenu = () => {
    mode(2);
    put('LG_GUI', 0x0103);
    put('HUD_ACTIVE_MODE', 1);
    put('FB_OSD_CHANNEL', 2);
    put('FB_OSD_BITS', 0x0f);
    put('RIM_CH', 2);
    put('RIM_BASE', 0x0a000000);
    put('RIM_DMA', 0x0a100000);
    vsc(2, 0x39c, 0x0a100000);
    vsc(2, 0x450, 900);
    vsc(2, 0x60, 0x34);
  };
  const frame = () => [lab.sim.u32(0x9bb9039c), lab.sim.u32(0x9bb90060)];
  const menuCommit = () => lab.call(pc(0x60210f94), {d0: 2, a0: desc}, null, [0xf0, 28]);
  const guiPoll = () => lab.call(pc(sy.ui_hud_gui_poll), {}, null, [0xf0, 28]);
  check('menu first, delayed HUD cleanup keeps stock address and planes', () => {
    prepareMenu();
    menuCommit();
    assert.deepEqual(frame(), [0x0a200000, 4]);
    guiPoll();
    assert.deepEqual(frame(), [0x0a200000, 4]);
    assert.equal(lab.sim.u32(sy.RIM_CH), 0);
  });
  check('HUD cleanup first, restore until the menu takes over', () => {
    prepareMenu();
    guiPoll();
    assert.deepEqual(frame(), [0x0a000000, 0x3f]);
    menuCommit();
    assert.deepEqual(frame(), [0x0a200000, 4]);
  });
  check('stock turns OSD1 off before cleanup of a yielded HUD', () => {
    prepareMenu();
    put('HUD_ACTIVE_MODE', 0);
    lab.call(pc(0x6020e7ff), {d0: 2, d1: 0x20}, null, [0xc0, 12]);
    guiPoll();
    assert.deepEqual(frame(), [0x0a000000, 0x20]);
    assert.equal(lab.sim.u32(sy.RIM_CH), 0);
  });
  put('LG_GUI', 0x0801);

  check('keep pages until HUD painting finishes', () => {
    put('FB_RETIRE', 1);
    put('HUD_BUSY', 1);
    const r = lab.call(pc(sy.fb_retire_pages), {}, null, [0xf0, 20], 10000, stop('fs_address_in_use'));
    assert.notEqual(r.pc, sy.fs_address_in_use);
    assert.equal(lab.sim.u32(sy.FB_RETIRE), 1);
  });
  put('HUD_BUSY', 0);
  put('FB_RETIRE', 0);

  if (sy.A53_PROG) {
    const byte = (addr, n) => lab.sim.write(addr, Uint8Array.of(n));
    const pollPower = () => lab.call(pc(sy.a53_bg_poll), {}, null, [0xf0, 64], 10000, stop('a53_pwr_sync'));
    const flag = (key, n) => lab.sim.word(sy[key] + 0x40000000, n);
    check('A53 cold boot uses a validated saved physical roll without arming capture', () => {
      const saved = ({slot = 20, version = sy.MF_VER, length, shift = 0, enabled = 1, mask = 0xfffff, bad = 0} = {}) => {
        const m = Buffer.alloc(length ?? (version === 12 ? 88 : version === 13 ? 92 : sy.MF_LEN));
        m.write('OM3M');
        m.writeUInt16LE(version, 4);
        m.writeUInt16LE(m.length, 6);
        for (const [off, value] of [[32, mask], [36, shift], [72, enabled], [84, slot]]) m.writeUInt32LE(value, off);
        m.writeUInt32LE((crc32(m.subarray(12)) ^ bad) >>> 0, 8);
        lab.sim.write(sy.MF_C, m);
      };
      put('FS_ON', 0);
      put('ph_cur_slot', -1);
      put('MF_CFG_FILMEN', 1);
      put('FB_LAST', 0);
      put('FB_OFF', 0);
      byte(sy.PH_HAVE, 1);
      byte(sy.PH_ACTIVE + 19, 1);
      byte(sy.PH_HAS_PHF + 19, 1);
      byte(0xa32a8749, 0);
      // The native boot test covers the SD probe. Here isolate the first
      // worker poll after the file has been opened and closed successfully.
      flag('a53_boot_dat', 1);
      const idle = label => assert.notEqual(pollPower().pc, sy.a53_pwr_sync, label);
      for (const cfg of [{enabled: 0}, {shift: 1}, {slot: 0}, {slot: 21}, {slot: 19},
                         {mask: 1}, {bad: 1}, {version: 11}, {version: 13, length: 88},
                         {version: 13, bad: 1}, {version: 14, length: 92}]) {
        saved(cfg);
        idle(JSON.stringify(cfg));
      }
      saved();
      for (const [key, n, restore] of [['SECBITS', 31, 1023], ['MS_A', 0, 61440],
          ['LG_GUI', 0x0103, 0x0801], ['FB_OFF', 32, 0], ['FB_LAST', 3, 0],
          ['MF_CFG_FILMEN', 0, 1], ['FB_SLOT', 1, 0]]) {
        put(key, n);
        idle(key);
        put(key, restore);
      }
      mode(1);
      idle('movie');
      mode(2);
      byte(0xa32a8749, 1);
      idle('already powered by stock');
      byte(0xa32a8749, 0);
      flag('a53_boot_dat', 2);
      idle('DAT missing');
      for (const version of new Set([12, 13, sy.MF_VER])) {
        saved({version});
        flag('a53_boot_dat', 1);
        const start = pollPower();
        assert.equal(start.pc, sy.a53_pwr_sync, 'pre-S1 power request');
        assert.equal(start.d1, 1);
        assert.equal(lab.sim.u32(sy.FS_ON), 0);
        assert.equal(lab.sim.u32(sy.ph_cur_slot), 0xffffffff);
        assert.equal(lab.sim.u32(sy.a53_armed + 0x40000000), 0);
        for (let i = 0; i < 20; ++i) idle('only one speculative request');
      }
    });
    put('FS_ON', 1);
    byte(sy.a53_done, 1); // S1 has retired the speculative boot path.
    check('A53 half-press fallback uses the current slot and retains power during capture', () => {
      byte(sy.PH_HAVE, 1);
      byte(sy.PH_HAS_PHF, 1);
      byte(0xa32a8749, 0);
      put('ph_cur_slot', 0);
      put('FB_OFF', 0);
      assert.notEqual(pollPower().pc, sy.a53_pwr_sync);
      lab.sim.word(sy.a53_armed + 0x40000000, 1);
      for (const key of ['FB_OFF', ...(sy.MF_CFG_SHIFT ? ['MF_CFG_SHIFT'] : [])]) {
        put(key, 1);
        assert.notEqual(pollPower().pc, sy.a53_pwr_sync);
        put(key, 0);
      }
      for (const slot of [-1, 20, 1]) {
        put('ph_cur_slot', slot);
        assert.notEqual(pollPower().pc, sy.a53_pwr_sync);
      }
      put('ph_cur_slot', 0);
      const start = pollPower();
      assert.equal(start.pc, sy.a53_pwr_sync);
      assert.equal(start.d1, 1);
      for (let i = 0; i < 14; ++i) assert.notEqual(pollPower().pc, sy.a53_pwr_sync);
      assert.equal(pollPower().pc, sy.a53_pwr_sync);
      byte(0xa32a8749, 1);
      assert.notEqual(pollPower().pc, sy.a53_pwr_sync);
      // The capture hook disarms before it has finished copying RAW.
      flag('a53_armed', 0);
      assert.notEqual(pollPower().pc, sy.a53_pwr_sync);
      flag('a53_job_ready', 1);
      flag('a53_bg_delay', 5);
      assert.notEqual(pollPower().pc, sy.a53_pwr_sync);
      assert.equal(lab.sim.u32(sy.a53_bg_delay + 0x40000000), 4);
      flag('a53_job_ready', 0);
      flag('a53_armed', 1);
      put('FB_OFF', 32);
      const off = pollPower();
      assert.equal(off.pc, sy.a53_pwr_sync);
      assert.equal(off.d1, 0);
      put('FB_OFF', 0);
      flag('a53_armed', 0);
    });

    check('darkroom EVF to TFT before histogram resumes', () => {
      const pages = lab.alloc(new Uint8Array(2 * sy.FB_PAGE_BYTES), 128);
      put('FB_PAGES', pages);
      put('FB_PAGE2', pages + sy.FB_PAGE_BYTES);
      put('A53_PROG', 15);
      put('A53_PREV_PTR', 0);
      put('MF_CFG_THEME', 0);
      const tick = d0 => lab.call(pc(sy.fs_tick), {d0}, null, [0xf0, 48], 5000000);
      vsc(2, 0x60, 0);
      vsc(1, 0x60, 0x27);
      vsc(1, 0x720, 0x01000000);
      vsc(1, 0x420, 1024);
      vsc(1, 0x424, 768);
      tick(2);
      assert.equal(lab.sim.u32(sy.FS_OWNER + 4), 1, 'EVF publish');
      const page = lab.sim.u32(sy.FB_FRONT_PAGE);
      assert.equal(page, pages);
      const frames = lab.sim.u32(sy.A53_FRAME_CNT);
      vsc(1, 0x60, 0);
      guiPoll();
      assert.equal(lab.sim.u32(0x9bb90060), 0);
      vsc(2, 0x420, 900);
      vsc(2, 0x424, 600);
      vsc(2, 0x60, 0x37);
      guiPoll();
      assert.equal(lab.sim.u32(0x9bb90060), 0x37, 'stock IMG2');
      vsc(2, 0x60, 0x27);
      vsc(2, 0x424, 0);
      guiPoll();
      assert.equal(lab.sim.u32(0x9bb90060), 0x27, 'incomplete TFT geometry');
      vsc(2, 0x424, 600);
      for (const key of ['FS_BUSY', 'FB_RETIRE', 'FB_SLOT']) {
        put(key, 1);
        guiPoll();
        assert.equal(lab.sim.u32(0x9bb90060), 0x27, key);
        put(key, 0);
      }
      guiPoll();
      assert.equal(lab.sim.u32(sy.FS_OWNER + 4), 2, 'GUI must bridge the missing TFT callback');
      assert.equal(lab.sim.u32(0x9bb90060), 0x30);
      assert.equal(lab.sim.u32(0x9bb90394), page >>> 4);
      assert.equal(lab.sim.u32(sy.A53_FRAME_CNT), frames);
      const geometry = () => [...lab.sim.read(sy.FS_OWNER + 72, 48)];
      const handoff = geometry();
      tick(1);
      assert.equal(lab.sim.u32(sy.FB_FRONT_PAGE), pages + sy.FB_PAGE_BYTES);
      assert.deepEqual(geometry(), handoff, 'same descriptor as normal TFT render');
      vsc(2, 0x60, 0);
      vsc(1, 0x60, 0x27);
      tick(2);
      assert.equal(lab.sim.u32(sy.FS_OWNER + 4), 1);
      vsc(1, 0x60, 0);
      vsc(2, 0x60, 0x27);
      put('LG_GUI', 0x0103);
      guiPoll();
      assert.equal(lab.sim.u32(0x9bb90060), 0x27, 'menu wins over pending handoff');
      put('LG_GUI', 0x0801);
      put('A53_PROG', 0);
      lab.call(pc(sy.fs_clear), {}, null, [0xf0, 24]);
      guiPoll();
      assert.equal(lab.sim.u32(0x9bb90060) & 0x30, 0x20);
    });

    check('native film still, EVF to TFT and DMA retirement', () => {
      const base = 0xab000000, evf = base + 0x100000, ctrl = base + sy.A53_CTRL_OFF;
      const publish = a0 => lab.call(pc(sy.a53_hd_publish), {a0});
      const busy = () => lab.call(pc(sy.a53_hd_busy), {d0: base}, null, [0x80, 8]).d0;
      const tick = d0 => lab.call(pc(sy.fs_tick), {d0}, null, [0xf0, 48], 5000000);
      const assertStill = (v, addr, w, h, pitch) => {
        const reg = offset => lab.sim.u32(v + offset);
        assert.equal(reg(0x394), addr >>> 4, 'source');
        assert.equal(reg(0x438), w === 800 ? (50 << 16) + w : w, 'horizontal geometry');
        assert.equal(reg(0x43c), h, 'height');
        assert.equal(reg(0x3ac), pitch);
        assert.equal(reg(0x3c4), pitch);
        assert.equal(reg(0x504), 0, 'no interpolation');
        assert.equal(reg(0x508), 4096);
        assert.equal(reg(0x510), 4096);
        assert.equal(busy(), 1, 'DMA must keep Pool-3 alive');
      };
      lab.sim.word(ctrl + 152, 0);
      publish(ctrl);
      assert.equal(lab.sim.u32(sy.A53_HD_BASE), 0, 'legacy engine');
      lab.sim.word(ctrl + 152 + 16, 0x48444f4b);
      publish(ctrl + 16);
      assert.equal(lab.sim.u32(sy.A53_HD_BASE), 0, 'unaligned pool');
      lab.sim.word(ctrl + 152, 0x48444f4b);
      publish(ctrl);
      assert.equal(lab.sim.u32(sy.A53_HD_BASE), base);
      put('A53_PROG', 100);
      put('A53_PREV_STAGE', 2);
      put('A53_SWEEP', 15);
      put('A53_PREV_PTR', 0);
      vsc(2, 0x60, 0);
      vsc(1, 0x60, 0x27);
      vsc(1, 0x720, 0x01000000);
      vsc(1, 0x420, 1024);
      vsc(1, 0x424, 768);
      tick(2);
      const bank = lab.sim.u32(sy.FB_FRONT_PAGE);
      assert.equal(lab.sim.u32(0x9bb88394), bank >>> 4, 'finish the reveal first');
      put('A53_SWEEP', 16);
      tick(2);
      assertStill(0x9bb88000, evf, 1024, 768, 128);
      vsc(1, 0x720, 0);
      vsc(1, 0x730, 410);
      vsc(1, 0x424, 384);
      tick(2);
      assertStill(0x9bb88000, evf, 1024, 384, 128);
      assert.equal(lab.sim.u32(sy.FS_LV_H), 768, 'two fields share a full-height still');
      vsc(1, 0x60, 0);
      vsc(2, 0x420, 900);
      vsc(2, 0x424, 600);
      vsc(2, 0x60, 0x27);
      guiPoll();
      assertStill(0x9bb90000, base, 800, 600, 104);
      tick(1);
      assertStill(0x9bb90000, base, 800, 600, 104);
      assert.equal(lab.sim.u32(sy.FB_FRONT_PAGE), bank, 'keep picker banks separate');
      lab.call(pc(sy.a53_screen_retire), {}, null, [0xc0, 12]);
      assert.equal(lab.sim.u32(sy.A53_HD_BASE), 0);
      assert.equal(lab.sim.u32(sy.FS_OWNER), 0);
      assert.equal(lab.sim.u32(0x9bb90060) & 16, 0);
      assert.equal(busy(), 0);
      // The new engine acknowledges the complete native sweep. Check every
      // descriptor, including the same-step handoff and the final hold.
      lab.sim.word(ctrl + 152, 0x53574f4b);
      publish(ctrl);
      assert.equal(lab.sim.u32(sy.A53_HD_SEQ), 1);
      put('A53_PROG', 96);
      put('A53_SWEEP', 0);
      vsc(2, 0x60, 0);
      vsc(1, 0x60, 0x27);
      vsc(1, 0x720, 0x01000000);
      vsc(1, 0x424, 768);
      for (let k = 1; k <= 11; ++k) {
        const addr = base + 0x280000*k;
        if (k <= 6) {
          tick(2);
          assertStill(0x9bb88000, addr + 0x100000, 1024, 768, 128);
        } else {
          tick(1);
          assertStill(0x9bb90000, addr, 800, 600, 104);
        }
        if (k === 6) {
          vsc(1, 0x60, 0);
          vsc(2, 0x60, 0x27);
          guiPoll();
          assertStill(0x9bb90000, addr, 800, 600, 104);
        }
        assert.equal(lab.sim.u32(sy.A53_SWEEP), k);
        assert.equal(lab.sim.u32(sy.FB_FRONT_PAGE), bank);
      }
      for (let i = 0; i < 2; ++i) {
        tick(1);
        assertStill(0x9bb90000, base, 800, 600, 104);
        assert.equal(lab.sim.u32(sy.A53_SWEEP), 16);
      }
      put('A53_SWEEP', 10);
      tick(1);
      assertStill(0x9bb90000, base + 11*0x280000, 800, 600, 104);
      lab.call(pc(sy.a53_screen_retire), {}, null, [0xc0, 12]);
      assert.equal(lab.sim.u32(sy.A53_HD_SEQ), 0);
      assert.equal(lab.sim.u32(sy.FS_OWNER), 0);
      assert.equal(busy(), 0, 'release while the final band is still visible');
    });
  }

  check('film box publishes IMG2 from GUI poll without histogram', () => {
    const fbPages = lab.alloc(new Uint8Array(sy.FB_RIM_OFFSET + 1664 * 600 + 256), 128);
    put('FB_PAGES', fbPages);
    put('FB_PAGE2', fbPages + sy.FB_PAGE_BYTES);
    put('FB_FRONT_PAGE', 0);
    put('FB_RETIRE', 0);
    put('FB_SLOT', 1);
    put('FB_OFF', 0);
    put('FB_PAINTED', 0);
    put('FB_PUBLISHED', 0);
    put('FB_Q_WRITE', 0);
    put('FB_Q_READ', 0);
    put('FB_CACHE', 0);
    put('FB_CACHE', 0);
    lab.sim.word(sy.FB_CACHE + 12, 0);
    put('FS_ON', 1);
    put('FS_BUSY', 0);
    put('FS_OWNER', 0);
    put('FS_BLACKOUT', 0);
    put('MF_CFG_THEME', 0);
    put('HUD_BASE_ID', 0);
    put('HUD_ACTIVE_MODE', 0);
    put('HUD_PAINTED_CH', 0);
    put('HUD_PAINTED_KEY', 0);
    put('UI_MATRIX_OPEN', 0);
    put('WL_NEED', 0);
    if (sy.A53_PROG) put('A53_PROG', 0);
    if (sy.S2_DNG_PROG) put('S2_DNG_PROG', 0);
    mode(2);
    put('LG_GUI', 0x0801);
    lab.sim.write(sy.EYE_WORD, Uint8Array.of(1));
    vsc(1, 0x60, 0);
    vsc(2, 0x3b4, 104);
    vsc(2, 0x40c, 1);
    vsc(2, 0x62c, 0x100);
    vsc(2, 0x420, 900);
    vsc(2, 0x424, 600);
    vsc(2, 0x60, 0x27);
    const guiPoll = () => lab.call(pc(sy.ui_hud_gui_poll), {}, null, [0xf0, 28], 40000000);
    guiPoll();
    assert.equal(lab.sim.u32(sy.FS_OWNER), 1, 'IMG2 owner claimed without histogram');
    assert.equal(lab.sim.u32(sy.FS_OWNER + 4), 2, 'IMG2 bound to Rear TFT');
    assert.equal(lab.sim.u32(0x9bb90060) & 0x10, 0x10, 'hardware IMG2 DMA enabled');
    assert.equal(lab.sim.u32(sy.FB_PUBLISHED), 1, 'left Film Box panel published once');
    assert.equal(lab.sim.u32(sy.FB_PAINTED), 1, 'settled on slot 1');
    // Second poll while settled must be a zero-publish no-op.
    guiPoll();
    assert.equal(lab.sim.u32(sy.FB_PUBLISHED), 1, 'settled GUI poll does not republish');
    // Switching to EVF must close Film Box cleanly even without histogram.
    lab.sim.write(sy.EYE_WORD, Uint8Array.of(2));
    vsc(2, 0x60, 0);
    vsc(1, 0x420, 1024);
    vsc(1, 0x424, 768);
    vsc(1, 0x60, 0x27);
    guiPoll();
    assert.equal(lab.sim.u32(sy.FB_SLOT), 0, 'EVF switch closes Film Box');
    assert.equal(lab.sim.u32(sy.FS_OWNER), 0, 'IMG2 released on close');
    put('FB_RETIRE', 0);
  });

  // DisplayLab checks sp and all four callee-saved registers on return.
  const dst = lab.alloc(new Uint8Array(1664 * 32), 16);
  const msg = lab.alloc(Buffer.from('M\0'), 16);
  put('HUD_RIM_PITCH', 1664);
  check('HUD glyph preserves caller', () => {
    lab.call(pc(sy.hud_draw_str), {a0: dst, a1: msg, d0: 32, d1: 0x4544}, null, [0xf0, 64], 100000);
    assert.ok(lab.sim.read(dst, 1664 * 32).some(v => v !== 0));
  });
  check('HUD line preserves caller', () => {
    lab.call(pc(sy.hud_draw_line), {a0: dst, a1: 56, d0: 0x10001, d1: 0x60008}, null, [0xf0, 48], 100000);
    assert.equal(lab.sim.read(dst + 1665, 1)[0], 56);
  });

  const pitch = 1664, size = pitch * 600;
  const rim = lab.alloc(new Uint8Array(size + 256), 128) + 128;
  put('FB_PAGES', rim - sy.FB_RIM_OFFSET);
  {
    const theme = 1;
    put('MF_CFG_THEME', theme);
    for (const view of ['lv', 'evf', 'mat']) {
      const name = 'hud_paint_s1_' + view;
      check(name + ' theme ' + theme, () => {
        put('HUD_NEED_BASE', 1);
        lab.sim.write(rim - 128, Buffer.alloc(size + 256, 0xaa));
        lab.call(pc(sy[name]), {a0: rim}, null, [0xf0, view === 'mat' ? 56 : 48], 40000000);
        assert.ok(lab.sim.read(rim - 128, 128).every(v => v === 0xaa), 'write before canvas');
        assert.ok(lab.sim.read(rim + size, 128).every(v => v === 0xaa), 'write past canvas');
        assert.ok(lab.sim.read(rim, 900).some(v => v !== 0xaa), 'empty canvas');
      });
    }
  }
} finally {
  lab.close();
}

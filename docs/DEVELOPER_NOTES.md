# OM-3 1.1 (build 1100) firmware port — working notes

All addresses: OM-3 runtime (decoded main + 0x60021020). E-P7 1.1 base 0x60020020.
Stock: OLY_E_147_1100_0000_0000_3.BIN sha 8c133084…696d, main 5e8d376e…7d59.

## Proven on the camera
- SD update: DCOLYMP/E1479999.BIN, hold OK at power-on; steady ~2 min, then blink. Restore = official file.
- Hue/lightness: builder 0x60518381, single call 0x60518615 (call …,[d2,d3,a2,a3],96), resume 0x6051861a.
  Output records at output(=(12,a2))+836, stride 24; hue +18, sat +20, light +22. Record r = UI sector 2(r%6)+r/6.
  Hue raw = -1000*ui moves yellow->orange->red (toward the NEXT sector; opposite to Caduceus' sim convention).
- Live view uses the same builder call.
- Profile number: getter 0x60063380(d0=63153, d1=0, a0=0) ,[d2,d3],12 -> 1..4 = COLOR1..4.
- Spare state: u16 0x62b4dd16 (= HLS event-manager singleton 0x62b4dc68 +174), boot-cleared, unreferenced.
- Half-press hook: 0x60415216 call 0x60415343,[d2,d3,a2,a3],36 -> resume 0x6041521b.
- Probe 2 (camera-proven): gate (SECBITS 0xa32de590 == 0x3ff, get_tid 0x6003193e == HLS tid 0x62b4dd14,
  media word 0x603692f8/0x60369300/0x60369308 == 0xF000), malloc 0x60024068 (class 1 pool 0xa2852000..0xa285d280),
  fopen 0x608d4d22, fclose 0x608d4d2b, fseek 0x608d4fb1 (2 SET, 0 CUR, 1 END), ftell 0x608d4f47, fread 0x608d4eb7,
  free 0x6002409a. File C:\OM3MOD\BUNDLES.BIN = Caduceus format with magic 'OM3B', OM-3 sha prefix.
  STATE: 0 none, 0xFFFF attempted, h = buf-pool+1 (block 1024 B).
- Code space used: section-1 tail 0x6031e920..0x6031ebf0 (FF from 0x6031e910, end 0x6031f000);
  section-4 tail 0x60a8f100..0x60a8f7f0 (FF from 0x60a8f088, end 0x60a8f800). Section-2 tail 0x607187a8 (92 B).
  Sections load 1..10 in order (0x600455c5…), loader 0x60045ed5 sets bit (id-1) in 0xa32de590.

## Colour Profile editor (emulator traces, om-emu E147 play session)
- Reach: OK (SCP, Picture Mode "COLOR 1" selected) -> OK (picture-mode screen, COLOR1-4 tabs) -> DOWN
  ("Color Vivid" item = the wheel; emulator cannot compose its plane: PLANC_UNOBSERVED).
- COLOR1 sector setting IDs 928..939 (E-P7 927..938 + 1). Cursor setting 2197: 1..12 sector, 0xFF = ALL.
- Main dial = value step; sub dial / arrows = sector; INFO toggles ALL (cursor 0xFF). Delete: no setting change.
- Editor step handler (E-P7 Up/Down family): 0x61223ef7 receives event 0x9004 (step).
- GUI save path: facade table 0x60e57474 (OM-3 API ids = E-P7 - 1): [1] 0x60b8781f is the editor's SetValue
  (called with 928 and 2197); H1 site = 0x60b8798b `call 0x60bb528f,[d2,d3,a2,a3],68`
  (d0 id, d1 value ((24,sp)), a0 inner ((a2)), a1 mode ((28,sp)); after: cmp 1,d0 -> else a3 = 128).
  Settings manager 0x60bb528f (cmp 4508 special case, as E-P7 0x60827440).
- Facade table 0x60e57474 (56 words; refs 0x60b869d2/f2; singleton ptr (0x60369acc), getter `call 0x60b8696a,[],4` -> a0).
  OM-3 api ids = E-P7 ids, but the OM-3 table has one extra word at [1]: +4 SetValue 0x60b8781f (d0 id, d1 mode, a1 value),
  +12 GetValue 0x60b86de7 (d0 id, a1 out -> d0 0; word 0x60e57480), +28 count 0x60b86e09, +32 value-by-index 0x60b87031,
  +40 selectable 0x60b86a01, +156 GetDefault 0x60b86e44 (word 0x60e57510). (+8 0x60b87ae2 is not used by the editor.)
- Editor records (56 B, key +0): 0x615adcc4/cfc/d34/d6c = keys 0x1540..0x1543 = COLOR1..4. +4 init 0x6122393a,
  +8 child_get 0x61223acd, +12 Up 0x61223ef7, +16 Down 0x612241b6, +36 event 0x61225d52, +44 INFO 0x6122661b.
  Parent: +96 key, +122 cursor index (0 = ALL path in Up), +124 child[0] (cursor), +128.. children 1..12; parent+68.. =
  record+36..: router 0x61223ca6: 0x900c/63541 -> +72, INFO 0x9014 -> +76, 0x9015 -> +80, 0x9012 -> +84, else +68.
  Child: +80 setting id, +92 count. Child refresh `call 0x611b20ea,[d2,d3,a2,a3],68` (a0 child).
- Descriptor table 0x615ae61c.. {u16 key, u16 13, u32 list}: COLOR1 2197 + 928..939, COLOR2 2198 + 940..951,
  COLOR3 2199 + 952..963, COLOR4 2200 + 964..975. Cursor setting 255 = ALL (OM-3 has no ALL globals; INFO toggles it
  via SetValue(cursor, 0, 1|255)). Key -> cursor id table 0x615b3db4 (0x6122809f).
- Stock setting getter 0x603f0111 (`call ...,[],4`, d0 id -> value). Settings manager 0x60bb528f (2 callers).
- fwrite 0x608d4da9 (`call ...,[d2,d3,a2,a3],24`, a0 buf, d0 1, d1 n, a1 fp -> count); fopen "w" works (emulator FS).
- Strings (en): 2761 "All colors@A028@", 2762 "Single color@A028@" (E-P7 2755/2756 + 6); no immediate use found yet.
  View part table at .data 0x6037a37c = [0x611c8260, 0x611c8296, 0x611c8335, 0x611c84a3] belongs to the 615/616
  (2-value) view, NOT the COLOR wheel. Guide label and wheel polygon producer for COLOR: still open.
- Section table 0x60029b28 {dest, flash, flag}; ends via 0x60045e6c. Free FF tails: s1 0x6031e910..f000,
  s2 92 B, s3 0x6081fe00..0x60820000, s4 0x60a8f088..f800, s5 0x60adb5a0..b800, s6 0x60f49580..9800,
  s8 0x617e45e0..4800, s9 0x619a966c..9800, s10 0x61aa42f0..4800. RAM = flash + 0x10021000.

## Editor test 1 (pp/ed1.s, build_ed1.py; emulator-verified, not camera-tested)
- = probe 2 + ed_get/ed_default (facade words), ed_set (0x60b8798b), ed_init/ed_info (records +4/+44), ed_trig in the
  half-press hook (save when dirty), ed_save/ed_wfile (.NEW -> .BAK -> .BIN, read-back verified), block zeroed at load.
- Heap P: +680 'OM3E', +684 axis (0 S, 2 Hue, 1 Light), +685 dirty, +686 status (1 saved, 2 no mem, 3 .NEW fail, 4 .BIN fail).
- INFO: S single -> stock (ALL) -> Hue -> Light -> S. Half-press resets the page to S and saves.
- Emulator: edits land in the right slot (COLOR1 slot 0, COLOR2 slot 1), save files CRC-valid, reload restores them,
  no-folder save fails cleanly (status 3), stock path without the loader unchanged. Wheel shape and guide text stay stock.
- Camera 2026-11-04: editor test 1 WORKS (H/L edit + shot, no freeze); the selected slice changes its own colour (sector map confirmed). User: confusing without a page label.

## Tools (this workspace)
- port/align.py (E-P7 -> OM-3 fuzzy matcher), port/xmatch.py (disasm helpers), dis/*.npz
- pp/build_probe2.py, pp/probe2.s/.ld, pp/probe2_test.py, pp/session_probe2.mjs (FIX_GATE=1), pp/card_add_file.py
- ui/nav.mjs (walk + PNG), ui/trace_edit.mjs (PC diff + register watch)
- om-emu (github.com/flatpanda/om-emu, Node 26); modelcheck needs --no-port.
- Camera test 2: 2761/2762 never shown on the OM-3 wheel (no label change). Wheel texts (photos): dial labels
  "Color <swatch>" / "Vivid ±0" (single), "Color All" / "Vivid All" (ALL), guide "Color All [INFO]" / "Color Select [INFO]".
  Not whole strings in the en table: composed from words (3231 "Color", 310/1663 "Vivid", 52/442 "All", 2114 "Select").
- Test 3 (out-ed3): string getter hook swaps "Vivid" (310, 1663) -> "Hue" / "Light" on axis 2 / 1. Unit-tested.
- Test 3 camera: no change ("Vivid"/"Color All" are not drawn from the string table; likely image text). Label parked.
- Wheel polygon producer FOUND: 0x60b1d08d.. (case 6): profile = setting 903 (1..4), cursor 2197..2200 -> (172,sp),
  12 x `mov id,d0; call 0x603f039d,[],4; movbu d0,(160+i,sp)` (slice 12 of COLOR1-3 via shared 0x60b1d354).
  Test 4 (out-ed4): 45 call sites -> ed_poly (Hue/Light values on those pages). Emulator: outline values follow the page,
  redraw on INFO and on every edit. ed_str/hook_str removed.
- OSD bitmaps (resource block 0101, image records at 0xa403d000 / 0xa46dd000): descriptor <6H3I> fmt 14, w, h, 8, 0, 0,
  size, payload, flags; stream header (h-1, w-1, type); type 11 = 64-bit groups of five 12-bit tokens (index<<4 | run-1),
  6877/6877 decode (osd/osd11.py). Guide pictures: 0xa49ecdf8 "Color All [INFO]" (175x50, payload 0xa49ebe40, 4022 B),
  0xa49edf88 "Color Select [INFO]". The main CPU re-reads the descriptor on every draw (emulator watch). "Vivid"/"Color"
  dial labels are not bitmaps there (font-drawn by the graphics engine?).
- Test 5 (out-ed5): GUIDES.BIN (OM3MOD, 'OM3G', CRC) loaded after BUNDLES into the heap (P+700); gd_set swaps the
  "Color All" descriptor size/payload to Hue/Light pictures on those pages, stock otherwise (ed_info/ed_init/ed_trig).
  Emulator: swaps on each page change; the draw reads our picture data.
- Test 6 (out-ed6): held-OK reset = event 0x903e -> router catch-all -> record +36 (stock 0x61225d52). ed_event (sec 10):
  stock reset with the page forced to Saturation, then the slot's hue/light zeroed, dirty, children refreshed + poke on
  H/L pages. Emulator: reset from the Light page -> sat 0 (stock), hue/light 0, saved on half-press.
- Test 7 (out-ed7): per-profile additive WB. Keys 34041 (A-B) / 38521 (G-M) read by getter 0x60063380 (type 9, s8
  sign-extended) at 12 sites (capture WB 0x60457982..cff, params 0x604631b2/c5, record 0x604876c3/d8) -> wb_get (sec 1):
  stock + slot +26/+27 when wb_flags (+25) & 0x81 == 1, picture mode 38017 (6 -> 40209) == 11, profile 63153; clamp +-7.
  WB page = axis 3 (INFO S -> H -> L -> WB -> S): Yellow (928+12k) = A-B, Green (938+12k) = G-M, other slices refused.
  ed_info/k_cur/ed_poly moved to sec-6 tail 0x60f49590. GUIDES.BIN v2: s3 (WB picture) at +24; limit 12 KB.
  Emulator (wb_get single-stepped inside the live session): 0 before, +2 after A-B +2 on COLOR1, survives reload,
  reset clears it. The 12 reads themselves do not run in the emulator (no capture pipeline): camera test needed.
- Front dial on the wheel: from slice 1, + goes to ALL, then 12, 11, ...; - goes 2, 3, ...
- Test 8 (out-ed8, sha e777043f...): '*' and the "Reset [OK hold]" guide come from stock is-default 0x6129bad6
  (GetValue vs GetDefault; the guide only shows when the profile is changed, which is why reset seemed missing after
  Hue/Light/WB-only edits). ed_isdef (sec10) wraps the 7 far calls (0x611d18a7/18e8/18f6/1939/1946/1953/1ac3) and
  ed_pmod replaces "COLOR profile changed?" 0x6129ba07 (5-byte jmp hook; near call 0x6129ba33 can't reach sec10):
  a sector id reads changed if its hue/light != 0 or the profile's WB is on and != 0. Emulator: Hue-only and WB-only
  edits show COLOR*/Vivid* and Reset; hold OK clears sat + hue/light/WB; '*' goes away. Mono loop 0x6129b9f0 untouched.
- Emulator screenshots: session_ed1.mjs token shot:FILE.png (lab.compose raw, channels look swapped).
- Test 9 (out-ed9, sha 7976c4f3...): whole-profile reset = hold OK on the "COLOR n" item of the picture-mode list ->
  event 0xf881 (63617) to every item; the wheel record gets it via the router catch-all (ed_event). ed_event now takes
  0x903e and 0xf881 (event kept at (24,sp), frame 28): stock reset on Saturation, then the slot's hue/light/WB cleared +
  dirty. Emulator: hue+light+WB -> hold OK on COLOR 1 -> all zero, every '*' and the Reset guide gone, saved (status 1)
  on half-press; wheel hold-OK unchanged; editing after the reset fine. (A single main-3 token = one step in the emu.)
- Test 10 (out-ed10, sha d68daeff...): the readout next to "Vivid" is built by 0x611d1308: cursor 2201..2204 (by
  picture mode 54/55/56/64), slice -> ids 916..927 (table 0x6154cd00), facade GetValue of that id. ed_get now maps
  916..927 on the Hue/Light/WB pages to 928 + 12k + slice (k = P+687 EDK, stored by ed_info) -> the readout follows
  the page (emu: Hue +2, Light -1, WB +1, Saturation +3). ed_isdef runs the stock compare with AXIS 0, so Saturation
  changes count on every page (Reset guide on the Hue page after a Saturation-only change). Was the same in tests 1-9:
  the readout always showed Saturation.
- Test 11 (out-ed11): WB page = 12 o'clock (sector 0) A-B +26, 6 o'clock (sector 6) G-M +27, 3 o'clock (sector 3)
  Blacks +47, 9 o'clock (sector 9) Whites +48 (Caduceus v0.19 slot ABI; loader range -5..5 there already), others
  refused. Blacks/Whites count for the '*' and are cleared by both resets.
  Tone ends = port of Caduceus E-P7 patches/tone_ends: stage list 0x605197cb.. (COLOR 0x60518573, luminance-LUT
  builder 0x60518db2 = E-P7 0x603b0a70, next 0x60518fa4 = 0x603b0c66). OM-3 offsets: R+1568 art override (E-P7
  1524), C+60 mask 0x4134063e (0x8268063e), O+3828 LUT pointer (2608), O+3832 buffer (2612), stock tone step clears
  O+0 bit 16 (E-P7 O+4 bit 8). Hook 0x605197d7 `call tone,[d2,d3,a2,a3],56` (stock f1ec cdcbf7f038), code sec 5
  tail 0x60adb5b0 (451 B). Profile via getter 63153 (as hl_pp). Frame 52 (d0 at +48: the getter call writes its
  return word at (0,sp)). In-session native test (token tonecall, 127 cases): LUT == ep7_tone.remap bit-exact,
  registers/MDR/sp preserved, idempotent, out-of-range = 0. Capture/LV pipeline itself not emulated: camera test.
- GUIDES.BIN v3 (sha 9f195ef3..., 9948 B): page 3 label "WB/BW" (mkguide2.py: same font 42, squeeze narrowed to
  0.74 so the fill fits cols 2..102); Hue/Light streams byte-identical to v2. No firmware change (test 11 stays).
  The emulator selects stream 3 on the WB page (desc 4052 B) but does not draw heap labels.
- Test 12 (out-ed12, pkg sha 22fe28ac...): per-profile Glow = port of Caduceus E-P7 patches/bloom + the bloom part of
  patches/lv_art. Stock Soft Focus passes (job flag 0x80) on COLOR jobs, weight by strength (942/881/819/748/666 =
  blur share 8..35 %). OM-3 map: converter 0x60555e47 (E-P7 0x603eab39), hook 0x60555ee5 (movbu (37690,a3),d0, 6 B)
  -> glow_flag; weight getter 0x605048c1 (E-P7 0x6039fee8, key ctx+48) -> glow_w (key 11: P+GLOW 688 -> w, else
  600); combiners 11 0x60504ecd / 12 0x60504f15; LV development handler 0x60479c01 (E-P7 0x60321d3b), its ctor call
  0x60479daf -> glow_lv (params +8 key, +12 flags, +40 type; type 0x3x not 0x1xx). Profile = getter 63153. Slot +28
  effect 1, +29 strength (Caduceus ABI). Code: sec-3 tail 0x6081fe10 (370 B); ed_poly moved to sec-8 tail 0x617e45f0.
  UI: INFO S -> H -> L -> WB/BW -> Glow (axis 4) -> S; Glow page 12 o'clock = strength 0..5 (negatives, other slices
  refused); '*', both resets, readout, save/reload verified in the emulator. Native ncall: 24 glow cases + tone 127 pass.
  GUIDES.BIN v4 (sha d53a7423..., 13192 B): s4 "Glow" at +28 after s3; loader limit raised to 24 KB (test 11 and
  earlier reject this file -> stock labels). Not emulated: the Soft Focus passes themselves (camera test).
  Glow colours: not built. Caduceus tried tints (chroma spread, test13b/13c: no visible colour; mask route: garbled
  frames; blur-buffer read: crash) and ships glow without colour (v0.14+).
- Test 13 (out-ed13, pkg sha 177b3df7...): test 12 (glow, never flashed) + page order Hue -> Saturation -> (stock
  Color All) -> Light -> WB/BW -> Glow -> Hue; ed_init opens the wheel on Hue (sets EMARK/EDK on first use).
  Readout label (stock "Vivid" picture, descriptor 0xa4cf688c 70x30, payload 0xa4cf6210/1660 B) follows the page from
  LABELS.BIN ('OM3L' | total | crc | 70 | 30 | size[5] by axis | streams from 36; Saturation/Light/Hue/WB/BW/Glow,
  osd/mklabel.py + mklabels_bin.py, 7928 B); lb_load (sec 4) / lb_check (sec 6) / gl_set (sec 8, from gd_set).
  The labels are pictures, not strings (string-table swaps change nothing); the emulator does not draw heap pictures
  and a wider (140 px) label also vanished there, so the labels keep the 70x30 box ("Saturation" font 25, squeeze 0.54).
  malloc above 16384 B never returns in the emulator: both loaders capped at 16 KB (GUIDES.BIN v4 13192 B unchanged).
  Bug found and fixed in emulation: gd_set had no scratch word, so its nested call's return word overwrote the saved a2
  of its caller (ed_trig then skipped the save); gd_set now reserves 4 B around the call.
  Crop modes (Caduceus ASPECT.md): 145 edits / 2 KB over 8 camera rounds on E-P7 (menu + SCP lists, static validator,
  capture/LV geometry, CapThr switches, size text, icons, boot clamp). Not started for OM-3.
- Camera 2026-11-04: test 13 -> "values move, no effect" on every page (Hue, Light, WB/BW, Glow): nothing rendered,
  existing recipes included; the save still ran (BUNDLES.NEW/BAK identical to BIN). Test 12 (= test 11 + Glow, old order)
  flashed as a bisect: Hue/Light/WB/BW work again, Glow shows nothing. So the test-13-only changes (ed_init opening on Hue +
  EDK/EMARK there, k_step reorder, gl_set readout-label swap of VDESC 0xa4cf688c, lb_load/LABELS.BIN 8 KB) broke rendering;
  exact cause not found. User: drop Glow entirely, keep the default page order, no readout labels.
- Test 14 (out-ed14, pkg sha bc18a10a..., ed1_test14.s/.ld, build_ed1_test14.py) = test 12 minus Glow (glow hooks back to
  stock, ext3 reused) + a Looks page. INFO: S -> (ALL) -> H -> L -> WB/BW -> Looks (axis 4, only when LOOKS.BIN loaded) -> S.
  Main dial on Looks: COLOR1-4 editor records +12/+16 (stock Up 0x61223ef7 / Down 0x612241b6, data words) -> lk_up/lk_down
  (ext3): look n +-1 with wrap 0..n; leaving 0 keeps the 64-B slot entry at P+BKUP(720)+64k, back at 0 puts it back; a look
  writes hue/light, +25 wb on, +26/+27, +47/+48, +31 |= 2; dirty; children refreshed + cursor poked (as ed_event).
  (The child value widgets cache their own value and clamp to -5..5, so the stock step path cannot reach > 5: verified.)
  P+LPTR 708 (heap copy of LOOKS.BIN), P+LIDX 712+k (look number, 0 = "My own"; cleared at load, by hand edits in s_dirty
  and by both resets). Readout on Looks = look number (ed_get 916..927 -> LIDX[EDK]); wheel cells read 0.
  Readout number tables extended at build time: 0x611d16e6 / 0x611d1757 `mov 0x6154caa0|0x6154caf8,a0; mov 11,d3` ->
  rd_sign/rd_mag (22 entries, -5..16) in the section-9 tail 0x619a9670 (FF from 0x619a966c). lk_load (ext8) after gd_load,
  lk_check (ext4). LOOKS.BIN v1 ('OM3K' | total | crc32(12..) | u16 1 | u16 n 1..16 | 16 zero | n x 32 looks | n x 16 names),
  generator looks/mklooks.py (== the Look Lab web tool, byte-checked). GUIDES.BIN = v4 layout with s4 "Looks" (13056 B,
  sha 0699cdb9...). Emulator: steps/wrap/restore/hand-edit reset/save verified, no LOOKS.BIN -> WB -> S.
- OM-3 Look Lab web tool: claude.ai artifact 45ab6f55-8f0c-4464-aae7-5d4384f6798e (looklab/), db doc lab/state, downloads
  (zip of OM3MOD/LOOKS.BIN [+ BUNDLES.BIN]); BUNDLES export byte-identical to the card file for the same values.
- Test 15 (out-ed15, pkg sha e56cea26..., ed1_test15.s/.ld, build_ed1_test15.py): per-profile looks, 5 each. Looks page
  (axis 4) = 12 o'clock spot only, value through the normal facade path (no record +12/+16 hooks, no readout tables):
  CELL -> P+LIDX+k (s8); ed_set -> s_look (sec 3): every -5..5 value is accepted and stored (the dial child caches what it
  asked for, so refusing desyncs it: seen in emulation, refused 3 then -1 gave no change); look = value 1..c_k, anything
  else = "My own" (backup P+BKUP+64k taken on leaving look 0, put back on return); then s_dirty2 (dirty + manager).
  LOOKS.BIN v2 (992 B fixed): 'OM3K' | 992 | crc32(12..) | u16 2 | u16 20 | c[4] (0..5) | 12 zero | 20 x 32 looks
  (COLOR k look j at 5k+j-1) | 20 x 16 names. looks/mklooks2.py == Look Lab (byte-checked). Emulator: COLOR1 and COLOR2
  (tab 'right') apply their own records; undefined/negative = own; restore and save verified.
- Look Lab v3 (artifact seq 5): recipe-card styling, 4 profile groups x 5 looks, db doc lab/state v3 (prof, own).
- Test 16 (out-ed16, pkg sha df0480df..., ed1_test16.s/.ld, build_ed1_test16.py): profile bank. Axis 4 page "Profiles"
  (GUIDES.BIN = osd/GUIDES_profiles.BIN, 13680 B, sha 4704f4d0...). 12 o'clock value 1..5 = COLOR k's bank profile,
  anything else = 0 = neutral. s_look (ext3): leaving profile e_old >= 1 -> pf_cap (ext3: slot hue/light/WB/BW + 18 stock
  settings via sget: sat 928+12k+s, contrast 908+k, sharp 904+k, shading 912+k, Sh 978+3k, Mid 977+3k, Hi 976+3k), then
  pf_put (ext9: slot <- record, flags |= 2, the 18 settings through `call manager,[d2,d3,a2,a3],68` with the SetValue's
  a0/a1). Hand edits and resets no longer clear LIDX. ed_trig: pf_wb (ext1) runs BEFORE the EMARK gate (menu-only edits
  count), captures selected profiles, CRC before/after -> DIRTY; after ed_save, pf_save (ext9) writes sel + CRC, then
  PROFILES.NEW and PROFILES.BIN (pf_w, ext6, read-back compare). pf_load (ext8): file checked by pf_check (ext4,
  tables pf_lo in ext3) -> bank + LIDX = sel; no file -> neutral heap bank; bad file -> no bank (page hidden, file kept).
  Stack-frame rule used: `call f,[d2,d3,a2,a3],N` saves the regs at N-16..N-1 of the callee frame; locals 4..N-17.
  PROFILES.BIN v1 1632 B: 'OM3P' | 1632 | crc32(12..) | u16 1 | u16 20 | sel[4] | 12 zero | 20 x 64 records (5k+v-1:
  hue12 light12 sat12, +36 wb on, +37 ab, +38 gm, +39 blacks, +40 whites, +41 contrast, +42 sharp, +43 shading, +44 Sh,
  +45 Mid, +46 Hi) | 20 x 16 names at 1312. profiles/mkprofiles.py == Look Lab profilesBin (byte-checked).
  Emulator (session_ed1.mjs IMAGE = out-ed16/main.bin, EMU = an om-emu checkout; new token `vals` reads the
  18 settings x 4 through the getter; snap shows lptr/lidx): switching saves/loads all 18 + slot (incl. +-7, +-2, -5),
  COLOR2 separate, write-back after S-page-only edits, save/reload with sel, bad CRC ignored, recipe bank loads exactly.
  Negative dial values show as -1..-5 but mean 0. Look Lab artifact seq 12: profiles UI, PROFILES.BIN export (sel 0) and
  import (replaces); older LOOKS/BUNDLES import as wheel-only profiles.
- Test 16b (out-ed16, pkg sha 4894d1f9...): Profiles dial limited to 0..5. The dial's value list is rebuilt from facade
  count (+28 word 0x60e57490, stock 0x60b86e09) and value-by-index (+32 word 0x60e57494, stock 0x60b87031) at every
  children refresh (editor open, each INFO page change; seen with WATCH). pf_cnt (ext10) / pf_vbi (ext8) return 6 /
  index 0..5 for the 12 o'clock id when AXIS 4 (shared check pf_is, ext1, macro PROFID); else stock. Emulator: stops at
  0 and 5, Saturation page still -5..5. Camera: test 16 confirmed working before this change.

## Control Panel (spectra/)

- `spectra/` is cakelesscoder/caduceus-ep7's `spectra/` at de53ffe plus an OM-3 mode, so both cameras share one tool.
  A camera switch sits above the header (`?camera=om3|ep7`, then localStorage `caduceus.camera`, then the build
  default `VITE_DEFAULT_CAMERA`; this repo builds with `om3`, upstream's default stays `ep7`). E-P7 mode is upstream
  unchanged: its LOOKS.BIN export is byte-identical to releases/v0.24 and all upstream tests pass with this spectra in
  an upstream checkout (they read `../bundles`, `../tools`, `../releases`, so outside that tree they fail).
- OM-3 additions: `src/om3.ts` (bank 4 x 5 positional, `toOm3` conversion, `profilesBin` / `readProfiles`,
  validation, first-visit bank of 20 library looks, `fromOldLookLab` for localStorage `om3-looklab` of the old
  single-page Look Lab), `src/om3names.ts` (NAMES.BIN, ported 1:1 from the old Look Lab, font `public/fonts/
  om3label.woff2` as a file because the CSP forbids data: fonts), `src/preview.ts` (`camera: 'om3'`: hue negated,
  no grain / effect, unsharp + shading from Sharpness / Shading), `src/pack.ts` (`advice.sharpness`), and the OM-3
  section of `src/main.ts`. Storage: `caduceus.om3.bank.v1`. Links: `ob1_` bank, `op1_` one profile
  (base64url(deflate(JSON))). Names: 15 characters (OM3_NAME_MAX).
- `tests/om3.test.ts`: PROFILES.BIN round trip and byte check against `card/mkprofiles.py`. Emulator check
  (out-ed18): a Control Panel PROFILES.BIN + NAMES.BIN load; Profiles 1 and 2 show descriptors of 2604 / 2188 B, the
  NAMES.BIN entry lengths, and load the profile's wheels.
- Pages: `looklab/` is the build (`cd spectra && npm ci && VITE_DEFAULT_CAMERA=om3 npm run build`, copy `dist/*`).

## v0.20 grain research (2026-11-05)
- E-P7 history (cakelesscoder docs/GRAIN_PORT.md, CHANGELOG v0.21/v0.22): combiner-32 grain on COLOR jobs = nothing
  visible on full-size stills; COLOR job + stock MONO mask/grain passes (grain_c) = colour, no grain. Never tried on a
  camera: the reverse, a real MONO job with its colour put back (MONO_COLOUR.md capture hooks, dropped by the user).
- OM-3 map (E-P7 -> OM-3): grain gains 0x604ec0ce -> 0x60667dc2 (110/300/600, 50/75/100 at +6); combiner selector
  0x603b5200 -> ~0x6052cf6x (0x0901 -> 31 at 0x6052d042, 0x0902 -> 32); handler 31 reads level request+1751
  (E-P7 1828; request offsets -77 around here), gain -> bank+148. HSL selector mode test 0x603b02bf -> 0x605185fd
  (sat request+1739, table 0x606ba608, control (0x606bb1d8), general path 0x6051863f). Chroma stage 0x603b132a ->
  0x6051958c (key (48,ctx), tone lookup 0x60519452 at 0x605195b2, COLOR result 0x60519568). Matrix stage filter id
  request+1731 at 0x605196d2 (E-P7 1802), matrix fn 0x605147a2 (E-P7 0x603acfe4). Mono curve flag request+1731 bit 7
  at 0x60518f41 ((107, req+1624)). Packer (E-P7 0x60353db9 merge) not found on OM-3 (different code shape).
- Test v0.20-t1 (pp/ed1_v20t1.s, out-ed20t1, pkg f8c1b71c...): every MONO capture renders neutral colour (g_sel: COLOR
  HSL call with a zero sat table; g_chr: no grey/toning constant; g_mat: filter id 0); grain/shading/route stock.
  Curve flag left as is (mono tone curve on colour). Camera question: colour + grain on a MONO profile with Film Grain on.
- Camera: test 1 BOOTLOOPS (recovered by flashing v0.19). Cause (static, likely): the hooked stage code lives in section 2
  and runs before later sections load; g_mat/g_zero sat in section 8 (FF at the time -> exception). Section 1-5 code is
  proven safe on that pipeline (hl_pp sec 1, tone sec 5). Test 1b (out-ed20t1b, pkg 314633d6...): g_sel sec 1, g_chr sec 3,
  g_zero+g_mat sec 4 (room from moving BUNDLES.NEW/.BAK path strings to secs 6/9; save path emulator == v0.19).
- Test 1b camera: boots; MONO JPEG still grey, Cb=Cr=128 exactly (stddev 0), grain strong. Grey comes from kind-3 dispatcher 0x60513115: format 0x0c04 -> grey list 0x60519ea5 (0x60519572 constant chroma). Test 1c (out-ed20t1c, pkg dd558c4b...): call there -> colour list 0x60519e87.
- Test 1c camera: still Cb=Cr=128 exactly. Conclusion: MONO route is luma-only end to end; colour + ISP grain not
  reachable without changing the route's image formats (E-P7 grain_c did the reverse: colour, no grain). Grain parked.

## v0.20 Extras research
- Art Effect -> job flag converter 0x60555e47 (E-P7 0x603eab39): capture+38225 = Art Effect id, jump table 0x606e5f88:
  1 Soft Focus 0x80, 2 Pin Hole 0x400, 3 Frame 0x8000, 4 White Edge 0x2000, 5 Star Light 0x40, 6/7 Diorama 0x100/0x200,
  8/9 Shade 0x800/0x1000; tail: capture+37690|37691 != 0 -> 0x800000 (mono grain/filter route) else cleared.
  Params: key at params+8 (u32 LE 0x000b0000 = COLOR), flags params+12 (= a2). Callers 0x6054f6fa, 0x60553ac2, both
  after the key writer 0x60555d10.
- Work-list builder default path 0x604b917f tests the same flags for every key (0x80 at 0x604b9249 ...), as E-P7.
- Soft Focus weight getter 0x605048c1: key 0x01010065 uses its level, any other key w = 600.
- Test 2 (out-ed20t2, pkg d4db1f42...) = v0.19 + fx_hook at 0x60555e50: COLOR capture without an Art Effect gets
  COLOR1 Soft Focus, COLOR2 Frame, COLOR3 Star Light, COLOR4 none. Question: do Art Effect passes render on COLOR stills.

## v0.20 test 3 (Extras page + white frames) — built 2026-11-05, pkg b5268286…
- Extras page = axis 5 (INFO: … WB/BW → Extras → Looks). 12 o'clock slot+49 (Glow < 0; Clarity > 0 not rendered yet),
  6 o'clock slot+50 (Frame > 0). CELL folds Extras into the WB branch (+23, odd-bit sectors refused). LOOKS.BIN +47/+48.
- fx_hook at 0x60555e50 (section-2 tail + ext6 fx_fl): COLOR key 0x000b0000, no stock Art Effect → flags |= 0x80 / 0x8000.
  The converter's (0,sp) is its outgoing slot (calls 0x61a30a5a, never reads it), so no add -4,sp around the getter.
  Emulator ncall of 0x60555e47: glow+frame 0x8080, frame 0x8000, glow 0x80, MONO and stock Art Effects untouched.
- Emulator: the sub dial does not move the wheel cursor; main after sub = "All" (+1 on every cell), same on the stock WB page.
- Component 2 frame pairs: directory {addr,size} at +0x400, entries 1..26 (odd = layer, even = window mask), JPEG at +0x20,
  zero padding. Masks are exact binary rectangles (not 8-aligned). New layers (firmware/frames.py): white outside the
  window, black for 8x8 blocks wholly inside it → correct for lerp and additive blends. Header = libjpeg q=1 4:2:2
  layout, byte-identical to the stock headers; pure-Python DC-only encoder (matches libjpeg on all-white images).
  comp2 sha 3d9fd442… → 3185b34e…; checksum = same wordsum rule as main.

## v0.20 test 4 (Film page + merged Extras, Caduceus layout) — pkg cdf9b961…
- INFO: Film(4) → S → (All) → H(2) → L(1) → Extras(3) → Film. Axis 5 gone; WB/BW page merged into Extras.
- Extras slice i (0 = 12 o'clock, clockwise) via xt_tab {slot byte, min, max}: 1 NR +51 (0..3), 2 Glow/Clarity +49,
  3 A-B +26, 4 G-M +27 (both set wb_flags bit0), 5 Art +50 (Caduceus ids 0 off,1 Star,2 Pin Hole,3 -,4 White Edge,5 Frame),
  6 Blacks +47, 7 Whites +48, 8 none. Record +47 glow, +48 art, +49 NR. fx_ft maps art id → 0x40/0x400/0x2000/0x8000.
- Emulator: ranges hold (NR stops at 0), All mode steps every cell (stock behaviour), save/reload ok, ncall flags ok.
- Live view lead: 0x6046b86c (record → development request; same 0x9d05 error code as E-P7 0x60312f42) maps the
  Art Effect to job flags only for picture mode ≥ 100 (0x6046b8bb). COLOR hook there = Caduceus H2 analogue. Not in emulator.
- Code space is the blocker for NR/clarity/LV (≈90 B free in total). Plan: relocatable code block loaded from the card.

## v0.20 test 5 (code block from the card) — pkg db3fdf0b…, GUIDES.BIN 4aa16a60… (tag 0x58c632cc)
- GUIDES.BIN = pictures + code block at the end: code (linked 0x10000000) | relocs (bit31 abs +Δ, else PC-rel −Δ) |
  {tag, end−code, len, n}. x_load (ext6, from gd_load) checks the tag ('X' + 3 B of the image SHA with placeholder),
  `calls` entry 0 (PIC relocator, byte-wise fields), publishes P+XPTR (692; cleared at gd_load start).
- Stubs (section-2 tail unless noted): xp (STATE→P→XPTR, uses d0, retf), s_lv, s_nr; s_wt (ext5), s_cap (ext8).
  Hooks: 0x6046b8bb (29 B gate rewrite, COLOR → s_lv), 0x605048c1 (jmp s_wt), NR reads 0x603c8038 / 0x603e7891 (call s_nr),
  0x60555e50 (jmp s_cap). k_cur moved to ext1 for room.
- Block: cap flags (glow or clarity → 0x80, art table), lv flags (glow only), weight (glow 942..666, clarity 1100..1420 on
  combiner 11 / 1024 on 12; stock 600), NR (1 Std 0, 2 Low −1, 3 Off −2 after the real read).
- Emulator: relocated block == direct link at its address (except the relocator's own Δ constant); every entry's ncall
  matches the model; with an old GUIDES.BIN every hook is stock.

## v0.20 test 6 — pkg 18a65aa3…, GUIDES.BIN cd3c9f5b…
- Camera report (t5): INFO off 12 o'clock toggles All colors on every page (front dial). stock_info is reachable only via
  the record words, so k_go fell to stock; the only cursor-dependent check is k_cur (GetValue 2197+k). t6: a failed
  cursor read counts as "not ALL" (page step); the poke is skipped without a value. Unverified cause (emulator always reads).
- Forcing the cursor to 1 does not move the wheel: the dial widget keeps its own index (0x611b4570 SetValue from the
  widget's list[index]); a SetValue + view refresh leaves the index, so the next edit hits the old slice. Not used.
- Held-OK reset now clears slot +0..51 (adds Extras +49..51; +31 flags cleared, set again by the next H/L edit).
- t6b (pkg 8dee00e8…, GUIDES c25deb84…, tag 0x584f9219): the stock INFO handler's ALL id is 2201 + k (table 0x615ac0b4),
  not the wheel cursor 2197 + k. Entered from 12 o'clock, ALL shows as 2197 = 255 (2201 stays 1); from another slice as
  2201 = 255 (2197 keeps the slice). k_ad (stub → block +40) reads 2201, then 2197. Emulator: S → ALL → H from 12 and 3.
- ed_isdef now counts slot +47..51 (Blacks, Whites, Glow/Clarity, Art, NR) as changed: '*' and, likely, the stock
  Reset guide (the reset on an Extras-only change never reached ed_event before).

## v0.20 test 7 (Extras dial labels) — pkg 6eb202d3…, GUIDES ea1b9009…, LABELS.BIN v2 06bc64d5… (5686 B)
- The dial label ("Vivid", VDESC 0xa4cf688c 70x30, stock payload 0xa4cf6210 / 1660 B) names the Extras slice + value.
  ed_get's readout path (ids 916..927) calls vl_s (ext7) → block +48 xb_vl: Extras page slices 1..7 → label index from
  xb_vt {slot byte, mode (value / sign / fixed), first, max}; elsewhere stock. Only a 70x30 descriptor with the stock
  payload or ours is touched.
- Heap: the uncached pool is small (~45 KB, P/GUIDES/NAMES/LOOKS in it): 21 pre-encoded labels (36 KB) exhausted it
  in the emulator (malloc 0 at #20). LABELS.BIN v2 = 1-bit letter bitmaps (21 x 270 B); xb_rend draws fill 10, 1 px
  edge 7, grey 8 to 2 px and encodes type 11 into one 2 KB buffer, only when the label changes. Heap use ~7.7 KB.
  Emulator: every label byte-identical to mklabels.render + encode11.
- Bug found in emulation: a call from xb_vl wrote its return word over the saved a1 at (0,sp), ed_get then stored the
  readout into the block's code → crash on the next label. Fixed with a separate call slot.
- PROFILES.BIN fallback dropped (room): v0.17/v0.18 users rename PROFILES.BIN to LOOKS.BIN (same format).
- LABELS.BIN titles (user): NR, Glo/Cla, B/A/A-B as 'B' 'A' 'A/B', 'M' 'G' 'G/M' (sha 4fdee1ff…). Card file only.

## v0.20 release (repo)
- Sources: `firmware/src/editor.s` / `editor.ld` (= test 7 sources), `firmware/src/xblock.s` (the code block),
  `firmware/frames.py` (white frame layers), `card/mklabels.py` (LABELS.BIN v2), `card/mkguides.py` (pages Hue, Light,
  Extras, Film). `firmware/build.py` builds DCOLYMP + GUIDES.BIN (+ block) + LABELS.BIN, byte-identical to
  releases/v0.20 (pkg 6eb202d3…, GUIDES ea1b9009…, LABELS 4fdee1ff…).
- `tools/mkpatch.py` writes patch.json format `om3-patch-2`: main-image runs (gap-16 merge, 46 runs / 7540 B), plus
  `frames` {component 2, base, layers} that `firmware/patch.py` regenerates (region-only decode, checksum moved by the
  word-sum delta), plus `card_files`. Older patch.json files (format 1) build unchanged.


## v0.21 release (repo)
- Build: `firmware/build.py` makes pkg 9c423edb…, GUIDES.BIN d991fecd… (block relinked against this firmware: always
  pair them), LABELS.BIN 73a28cb9… (24 labels: + "Vig Cam", "Vig Off", "Grain"); releases/v0.21 patch.json 62 runs /
  7613 B. All three are the camera-tested files.
- Extras slices 8 VigFix (slot +52, record +50, 0..1) and 9 Grain (slot +53, record +51, 0..3); `xt_tab` holds each
  slice's slot byte and range. Shading Comp. (key 0x8c21) reads go through s_nr → block +32 (VigFix: 1 → 0).
- Grain, camera route (`xb_dev` at the s_cl hook 0x604955f1): on the COLOR still development request (kind 0, +14
  0x1000, +10 11) with Grain 1..3 and no Glow/Clarity/Art: request +1751 = level, +10 = 12 and context +48 = 12 (both
  needed), the stock MONO grain pass. The tone hook's gate accepts key 12 when +1731 == 0 (MONO has 0xa0), so
  Blacks / Whites still apply; WB / NR / VigFix are unaffected.
- Grain, CPU route (block +56, `xb_gs`, after the Soft Focus blend setup) only when Glow/Clarity or an Art Effect is
  on: luma-only, `research/grain/model.py` bit-exact, through the bus window per row, ~3 s per photo. Its loops run
  from the block's cached alias; only code without PC-relative calls into the firmware may (relocations assume the
  uncached address).
- Lessons: `fb`-prefixed AM33 forms (e.g. `movbu (d8,An),Am`, `movhu (d8,An),Am`) misbehave on the camera and fault
  in om-emu: use data registers (the build should show 0 `fb` opcodes in the block). Hooks on the capture / AE / WB
  paths stay in flash (a block-resident wb_get rebooted at half-press). Dial list answers (facade +28 / +32, `pf_cnt` /
  `pf_vbi` → block +96 / +104 through cached trampolines) must be frameless leaves: deeper frames restarted the camera
  on switching to COLOR.
- Looks: `lk_hold` (ed_event) → block +88 `xb_lkh`: event 0x903e on the Film page with a look selected → `pf_cap`
  (save), 0xf881 (OK held on "COLOR n") → LIDX 0 + reset; every reset goes through `xb_rpre`, which re-reads children
  1..12 with AXIS 0 first (the Film / Extras dial lists clamped the stock reset's values: COLOR4 12 o'clock −4 → 0).
- `*`: `ed_pmod` = stock loop through `ed_isd0` (factory compare on every page; `ed_isdef` itself still says
  "default" on the Film page so no Reset guide shows there). Film 0 = `pf_dflt`: the stock GetDefault 0x60b86e44
  (not facade +156, which `ed_default` answers 0 on non-Saturation pages).
- AWB fine-tune keys 7401/7433 (A-B) and 7417/7449 (G-M) added to `wb_get` (capture branch 0x60457d22 / 0x60457ae4,
  population 0x618e6610..).

## v0.22 Sharp (branch v022-sharp)
- Extras slice 10 Sharp: slot +54, record +52, −5..+2 (`xt_tab` .byte 54,-5,2; `pf_bt` 52→30 of the slot block;
  `pf_lo[52]` −5; label mode 3 in `xb_vt`: −5 → "Sharp Off", labels 24/25, LABELS.BIN n 26).
- Capture: the stills Sharpness read 0x603e767f (`call getter`, d0 0x8119, sid 7; result halfword → capture +37648)
  goes through `s_nr` (`.hook_sh`) → block +32 `xb_nr`: for a COLOR 1–4 still the slot's Sharp, −5 sent as −7. The
  value feeds the gain helper ~0x60513d10 (index = class base 4..7 + sharp, clamped 0..10: −7 → index 0 for every
  class) and the other copies of +37648 (0x6054fbfa, 0x60553d33, 0x60560da1, 0x604569c7); the readers seen clamp or
  map it. Camera test 1: Off clearly softer than 0, +2 crisper, fine with quick grain.
- Stock row: the Picture Mode column builder 0x611bd814 switches on the picture mode through the table at 0x61533520
  (key mode + 1); COLOR 1–4 (54/55/56/64) went to 0x611bd8fd (`mov 0x61530758,a3` then the shared `mov 6,d0`).
  Their four table words now point at `pm_color` (ext8: same list, 5 rows), and the list's last two words are
  swapped at build time (`DATA` in build.py) to [111, 5397, 5398, 5399, 8 Contrast, 7 Sharpness], so item 7
  (Sharpness) drops off. The hold-OK reset list (0x61536324 table, used by 0x611c3bd5) is unchanged, so a reset still
  zeroes the hidden stock Sharpness. `ed_pmod` skips ids 904..907 for the `*`.
- Control Panel: `advice.sharpness` is the Sharp value (−5..+2); `profilesBin(bank, fw)` with fw 22 / 21 / 20
  (localStorage `caduceus.om3.fw`); `readProfiles` takes +52, else +42.

## Film sims (Control Panel, after v0.21)
- 60 looks in `spectra/src/data/om3films.json`, one per film, made by `python3 spectra/scripts/films.py` from short
  hand-written recipes (overall and per-family saturation, hue and lightness, WB shift, Contrast and tone). They're
  our own designs, from public descriptions of each film (maker data sheets, reviews, sample photos) and tuned by eye
  on the sample photos in the preview model; no LUTs, presets or other people's looks are used. Edit the recipes,
  not the JSON. (62 looks since Cuban Negative.)
- Camera grading (2026-11-11): `GRADED` in films.py replaces each look's colours, WB, split (and, for the camera's
  20, tone and Contrast) with values fitted to the camera's measured response (`research/film-grading/`): the 20 to
  film references (camera-tested v6), the rest so the camera matches the recipe's preview. A new recipe: grade it
  with `research/film-grading/grade.py` and add its line (`films.py --recipes` writes the ungraded looks).
- Sharp (v0.22): `SHARP` in films.py (name → −4..+2, unlisted 0), written as `sharp` in the JSON and set by `filmLook`.
  main.ts gives film looks already in a list their film's Sharp once (localStorage `caduceus.om3.filmsharp`), only
  where the look's own value is still 0.
- No grain, Glow / Clarity or Art Effect in any film sim or in the start-up looks (`defaultBank` clears them from the
  library looks it uses); those stay the user's choice.
- Older film sim names (from earlier lists) map to the film that replaced them (`aliases` in the data), so looks added
  before keep their film for Reset look and the in-list marks.
- Not included: films the OM-3 controls can't make convincingly (redscale, cross-processing, heavily expired instant
  film).
- The looks are only as good as the preview model (`src/preview.ts`) is of the camera; check a film on the camera
  before trusting it for anything critical.

## v0.40.2 release (feature/grain-colour: main 69e3438 (v0.40.1) + grain colour g6 811d96d + faster tile 21e0916; 2026-11-19)

- Firmware: the camera-tested test build's sources (E1479999.BIN 218b018a…e22f, "v0.40.1gc2 (grain colour, faster)",
  owner 2026-11-19: "That works really well") with `firmware/VERSION` "v0.40.2". E1479999.BIN da59432c…4d7b;
  `patch.py --release v0.40.2` makes it byte for byte. The shorter version name moves the code after `lg_ver` (ext13)
  by 24 bytes; nothing else differs.
- Grain colour g6 (editor.s `tg_bnd`, `tg_vt`, `tg_h6c`, `tg_g4p`; model `research/grain/tile_model.py` G6_C, g6_tile):
  Cb / Cr made on every band row (g4: every other row, each serving two pixel rows), vertical taps on full rows (Fine /
  Medium 1-1, Coarse 1-3-3-1), horizontal on the 2-px samples (Fine / Medium 1, Coarse 1-6-1); Cr sigma 9 (Cb 16). Y
  as v0.40.1 byte for byte. Cb / Cr rings of 3 rows: work buffer 15,832 B.
- Faster tile (21e0916, same bytes): crossfaded strip rows made in the work buffer (W and W2 = V's room) and blended
  once into the tile; 16-byte copy loops (`tg_cp`, `tg_rc`); two outputs a turn in the filters (TGH); one-compare clamps
  (TGCL). om-emu steps a tile Fine / Medium / Coarse 8.5 / 16.5 / 22.9 M (v0.40.1 9.5 / 18.7 / 24.2 M). ext12 261,984 B,
  ext13 75,904 B, loader end word unchanged (0x60fbf000).
- LookLab: the grain preview's colour planes at full height with the g6 taps and Cr sigma 9.

## v0.40.1 release (release/v0.40.1 = try/fix88-grain4 4b0c363: main b4b3161 + fix/88-film-wb 1182a7b + feature/better-grain-g4 42e7626; 2026-11-19)

- Firmware: the combined test build's sources (E1479999.BIN 4f7393a5…3ecd, camera-tested 2026-11-19) with
  `firmware/VERSION` "v0.40.1". E1479999.BIN 0df560d2…fd41; `patch.py --release v0.40.1` makes it byte for byte.
- Grain g4 (editor.s `tg_fill` and friends, ext12 / ext13; model `research/grain/tile_model.py` G4_SIZE): round
  separable filters (Fine 1, Medium 1-3-1, Coarse 1-3-3-1; Cb / Cr at half size, Coarse 1-3-1) instead of the w x w
  box, and rows 128..767 from 40 x 128 px blocks of the 128-row band (some upside down, joins crossfaded) instead of
  full-width strips. Same tile format and levels. Loader end word 0x60fbf000 (GX4-proven reserve).
- #88 (editor.s `fw_*`, ext13): a film's A-B / G-M is written as the camera's stills WB fine-tune for the film's WB
  mode (table 0x615d1944) when the film is picked (`fw_apply` -> `fw_ft`), kept back into the film when it is left
  (`fw_keep` -> `fw_kft`), synced at each half-press (`fw_sync`, the first one of a power-on writes) and when
  Picture Mode opens (`fw_pm`); `wb_get` no longer adds it. A new film set re-applies the on-screen film's WB (`fw_nf`).
- LookLab: the grain preview's tile uses the g4 filters; the WB Compensation help text. Extras as v0.40.

## v0.40 release (release/v0.40 = try/v0.40-beta v0.40-beta3 ad6c7a5 + main + feature/looklab-camera-match + feature/tour-v040; 2026-11-19)

- Firmware: v0.40-beta3's sources with `firmware/VERSION` "v0.40" (the only firmware change; the Firmware Version page
  shows "Caduceus : 0.40"). E1479999.BIN 1e039ee2…1c37; `patch.py --release v0.40` makes it byte for byte.
  v0.40-beta3 (6b004005…f6e1) was camera-tested as fixes-1 (2026-11-19).
- v0.40-beta2 (d0bfd03): screen info s3, 17 rows (Subject Detection, Exposure Level Meter, Image Aspect on their own).
- v0.40-beta3 (ad6c7a5): #85 (lg_write no longer writes CADLOG in the shutter task: task CADLOG polls every 100 ms and
  writes when the button is up), Halation h8 -> h7 with a yield while half-pressed (hl_yld, cap 800), #86 (newfilms.s,
  ext13: a new set is made fresh in every mode, at the first half-press). Details: `research/NOTES.md`.
- LookLab: `feature/looklab-camera-match` (calibration cards, crop previews, Film Grain 1..5 + Grain Size, Border read
  signed, "?" help), and the Halation preview back to h7 (no wide layer) as the firmware.
- Extras: CURVES.BIN as v0.30, LOOKS.BIN / DEBUG.TXT as v0.29+, the photo code kit as v0.40-beta2 (Border signed).

## v0.40-beta (try/v0.40-beta = try/v0.41-dev 2a86f1e; every part camera-tested 2026-11-18, then the package (f5771793…8c73); GitHub pre-release)

- Base: v0.40-alpha + `try/v0.41-dev`: grain g3 (the tile from a 128-row band, ~0.27 s), screen info s2 (`screeninfo.s`,
  `hook_si`, M + 0x3C000 'OM3I'), the Border inside the crop at every ratio (`cr_bdt` by Image Aspect id) and 32 px past
  a crop's cut sides (`cr_mr` / `cr_mp`, for the camera's 1600 px preview), Border -5..+5 (BD_BLACK; xb_cap routes any
  non-zero Border), PR #82 (crombach: pf_eq, s_cur, cv_draw, slot_any, `hook_rr`, rv_chk +152; at the merge bl_gv's new
  Border pre-check takes -5..5), PR #79 (Bensonson: 0x6090199e bne -> nop nop), Shading the camera's own (`XB_SH` 0; the
  s1 pass stays in, unused), live look (`lv_ref` in mx_go: C+60 |= 8 once per tone change per live output), #83 (cr_el
  restores the crop at the GUI's first state change with the films' early load; cr_sinr puts it back after each save of
  M while on; the start-up re-check stays as a safety net), fwver 1 (`hook_fv` 0x6120b698, the page's value boxes
  80 -> 300 px), framelines-1 (`cr_gvf` on 0x612385d1, frame table 0x60377760 styles 22 / 26 / 27 / 29 / 30 / 31).
- New: `static:comment-swallow` (an instruction line inside a `/* */` comment is not assembled; it found four).
- `tests/hooks.json`: `hook_si`, `hook_rr`, `hook_fv`, #79's site and the frame-table entries, each with the owner's
  OK. Suite on test 9: 99 of 99; on the beta build: see the release commit.
- `firmware/VERSION` "v0.40-beta (crops at switch-on, live looks, black borders)": this exact package is the one under the
  camera test; E1479999.BIN f5771793…8c73, `patch.py --release v0.40-beta` makes it byte for byte. The
  Firmware Version page shows VERSION's first word without its "v" (at most 9 letters, the room beside a Lens line):
  the first beta package (741c17da…fee1) showed no line of ours with a lens on (owner's camera).

## v0.40-alpha (try/v0.40-alpha = crop round 10 + section gates + PR #76 + try/v0.30.4; test 1, camera-tested 2026-11-17; GitHub pre-release)

- Base: `feature/crop-modes` (crop round 10) on `feature/border-live-view` (border preview 1) on `try/v0.31-alpha`
  (v0.30.4 + borders b1 / 1c + better grain g2c). Each part's record is in `research/NOTES.md` ("Photo borders b1",
  "Better grain g1 / g2 / g2b / g2c", "Border preview in live view", "Crop modes reopened" .. "Crop round 10").
- Crop modes (`firmware/src/crop.s`, `firmware/crop.py`): Image Aspect 5 (5:4), 6 (XPan), 7 (21:9) through the
  validator and the stills rule; the save guard (hooks `hook_crs` / `hook_crb` in section 1 behind `cr_g1` / `cr_g2`)
  saves the base ratio with a tag, and `cr_rst` restores the crop at the first shutter event; the screen spec
  (`hook_crg`), the histogram (`hook_crh`), the playback ratio label by picture (`hook_crk` notes the shape, `cr_ic`
  swaps 10930 / 10931) and the quality label (`hook_crq` notes the base size's record mode read-only, `hook_crr`
  passes it to the GUI's quality lookup). No stock result or layout changed in playback (rounds 9 / 9b rebooted with
  a changed label element).
- Section gates G1..G3 (`fix/section-gates`): `mx_g`, `tn_g`, `lv_g` in `.ext1` wait for section 6's ready bit
  (SEC_READY 0xa32de58c); `static:section-order` follows paths on past each crossing. It found `cr_rst`'s three
  section-7 calls (`ar_getv` / `ar_setv`): each now checks bit 0x40; not ready, the next shutter event tries again.
- `.ext1` had no room for both branches' gates (1816 / 1744): `pf_cnt` / `pf_vbi` moved to `.ext11` beside `sl_cnt` /
  `sl_vbi`, their only callers: `.ext1` 1704 / 1744.
- PR #76 (crombach, #75): Picture Mode's nine id-500 idle arms 8000 -> 30000 ms; `hook_tch` (0x612a8db3, section 7)
  -> `s_tch` raises a tap's re-arm to 30000 only in GUI state 0x0418.
- `tests/hooks.json`: crop's seven hooks and patch sites recorded with the owner's OK. Suite on the test build: 61
  pass, then all static checks pass.
- `firmware/VERSION` "v0.40-alpha (crop modes, start-up gates, PR #76)", 48 characters as test 1's: main.bin differs
  only in that string, the code-block tag and the built-in GUIDES CRC (42 bytes). E1479999.BIN fbef591d…72a2;
  `patch.py` makes it by default on this branch. Extras as v0.30.4-alpha.

## v0.30.4-alpha (try/v0.30.4 = main v0.30.3 + fix/72-record-keep + PR #70 + PR #73; test 5, camera-tested 2026-11-17; GitHub pre-release)

- #72: `gx_map` holds `el_pk` (the group's record keep, `cm_hp`) while the Picture Mode list (GUI state 0x0418) or the
  super control panel (0x0403) stays open (no state change, or one between the two), and keeps the record once at the
  state change that closes them. Since v0.30 it ran after every picture-mode change: many record writes a second
  while films were switched rebooted the camera (camera probe J). Tests `film-list-keeps-the-record-once-as-it-closes`,
  `control-panel-dial-keeps-the-record-once-as-it-closes` (driver tokens `count:` / `expect:count:`). The full probe
  record (A..J) is in `research/NOTES.md` "#72".
- PR #70 (crombach, #64): the wheel's dial labels encoded by build.py (`mklabels`), `fl_mk` copies them to the heap;
  the front dial skips Color All off Saturation (`ed_l` / `ed_r`); `ed_get`'s a2 fixed on Hue / Lum / Extras. Its
  label-size tests now take the sizes from the drawing code (raqm and non-raqm builds differ by a few bytes).
- PR #73 (crombach, #68): `st_run` and `s_lv` leave video and S&Q to the camera (`mx_photo`); `s_lv`'s body moved
  to `.ext11` (`s_lv6`). Test `video-keeps-the-stock-tables`.
- `firmware/VERSION` "v0.30.4-alpha (#72 fix, PR #70, PR #73; tested)", 47 characters as test 5's: main.bin differs only
  in that string, the code-block tag and the built-in GUIDES CRC (47 bytes). E1479999.BIN 90a0325a…7bd; `patch.py`
  makes it by default; `--release v0.30.3` still makes 60b6d954…. Extras as v0.30.3.

## v0.30.3 release (try/v0.30.3 = main v0.30.2 + feature/faster-halation h7 / h8 + PR #69 + the debug log change; test 3, camera-tested 2026-11-17)

- Halation h7 (`hl_run`, bit-exact with v0.30.2 in om-emu, 54-64 % fewer instructions on night frames; ideas from Caduceus
  for the E-P7's h6) and h8 (a wide layer, the broad one blurred HL_BLUR3 more times, added at HL_WIDE / 256: a longer,
  even tail; the bright-frame count unchanged). `research/halation/model.py` and LookLab's preview follow h8;
  `halation-matches-the-model` checks the camera code against the model.
- PR #69 (crombach): `cv_ev` / `mx_ev` take the event's whole click count (clamped); `cv_draw` scans each row's column
  range per curve; `st_all` computes the split toning / curve basis once per table entry; `sd_crc` a nibble at a time
  (`sd_nib`). No hook. Tests `look-tables-match-the-model`, `rgb-page-counts-every-click`.
- Debug log: `lg_pr` notes the shutter handler's event byte (18,sp) (0x0100 half-press, 0x0101 release); `lg_due` writes
  the report only at a release and not at a burst's release (2+ photos since the half-press). Test
  `debug-log-written-at-releases-only`.
- `firmware/VERSION` "v0.30.3 (faster halation + PR #69, camera-tested t3)", 52 characters as test 3's: main.bin differs
  only in that string, the code-block tag and the built-in GUIDES CRC (53 bytes). E1479999.BIN 60b6d954…f546; `patch.py`
  makes it by default; `--release v0.30.2` still makes 7fbd3957…. Extras as v0.30.2 (CURVES.BIN by hand).

## v0.30.2 release (feature/fix-65-review on main 91ca69d; test 1, camera-tested 2026-11-17)

v0.30.1 plus the #65 fix: `xb_rv` (xblock), called by `xb_cap` before it stores the COLOR job's flags, asks the camera's
job-type mapper 0x60555b58 (a0 = the source request at params+4) and clears 0x40 / 0x80 for types 0x1xx / 0x4x, the
shot's small extra developments (0x110 / 0x120 for capture kinds 0x2001 / 0x2006; the saved photo is 0x1000), as the
camera does for Art Filter jobs (E-P7 strip 0x60353b15; idea from Caduceus for the E-P7 v0.31 `patches/recview`). No new
hook; the block grew by xb_rv. The review picture and the playback preview show the film without Glow / Halation.
- `firmware/VERSION` "v0.30.2 (Image Review fix for #65, camera-tested t1)", 52 characters as test 1's: main.bin differs
  only in that string, the code-block tag and the built-in GUIDES CRC (51 bytes). E1479999.BIN 7fbd3957…445b;
  `patch.py` makes it by default; `--release v0.30.1` still makes c2b583fd…. Extras as v0.30 (CURVES.BIN by hand).

## v0.30.1 release (try/v0.30.1 = main 89b3520 with PR #67; test 1, camera-tested 2026-11-17)

v0.30 plus PR #67 (crombach, #66): `.hook_pe` at 0x611d059c, the end of the Picture Mode update (stock `mov (12,sp),d0;
cmp 0,d0; bne 0x611d05b2`, replayed by `gr_end` through pe_back 0x611d05a2 / pe_ret 0x611d05b2), gives the bottom bar's
holder its own scene back after the update publishes the new row's values; `gr_upd` only clears `gr_flag`. Test
`grid-row-gives-the-bottom-bar-back`; the flash itself is camera-only ("Past regressions" in `research/TESTING.md`).
- `firmware/VERSION` "v0.30.1 (menu flash fix, crombach, camera-tested t1)", 52 characters as test 1's: main.bin differs
  only in that string, the code-block tag and the built-in GUIDES CRC (53 bytes). E1479999.BIN c2b583fd…4bc5;
  `patch.py` makes it by default; `--release v0.30` still makes 481f3678…. Extras as v0.30 (CURVES.BIN uploaded by hand).

## v0.30 release (try/v0.30-dl9 with main and feature/tour-v030 merged; test 13, camera-tested 2026-11-16)

v0.29.5 plus: RGB curves (`firmware/src/rgbcurves.inc`: the engine in st_run, record 'OM3R' at M+0x3B100, the RGB row
and page) and Color Mix (the per-film 3 x 3 matrix `mx_go` at the camera's own colour-matrix call, the Mix row and its
ring page), both photos only (`mx_photo`); the colour menu (pm_list order, cell pictures, titles, R / G / B headers);
CURVES.BIN v1 (`docs/FORMATS.md`, `card/mkcurves.py`, `firmware/src/curvesfile.inc`: the file's copy at M+0x3BE20, read
from the card at the first shutter event, each entry checked against its LOOKS record's CRC-32); the debug log dl9;
PRs #55 (#53: no film work in video / S&Q), #56 (early load from M at the GUI's first state change, no card read), #57 /
#58 / #63 (the emulator suite, om-emu pin) and #59 (#54: `rc_go` waits for the mode's code, B counts as a mode, the
label held blank during the wait, data item 38 written back to redraw it); `vf_def` answers the Noise Filter rows' default
with the camera's own Noise Filter. Details: `research/NOTES.md` ("RGB curves", "Colour mix", "Colour menu", "v0.30 test 8"
to "v0.30 test 13", "Debug log dl8" / "dl9").
- `firmware/VERSION` "v0.30 (colour mix and RGB curves, camera-tested t13)", the same length as test 13's: main.bin
  differs only in that string, the code-block tag and the built-in GUIDES copy's CRC (53 bytes). E1479999.BIN
  481f3678…7a54; `patch.py` makes it by default. Suite on the release build: all pass.
- Release extras: `CURVES.BIN` 4c009f9c…2291 (test 9's sample: LookLab's 20 against v0.29.5's LOOKS.BIN, camera-tested
  from test 9 on), uploaded to the GitHub release by hand (`.github/workflows/releases.yml` attaches only the older
  extras; changing it needs a token with the `workflow` scope); `LOOKS.BIN`, `DEBUG.TXT` and the photo code kit as v0.29.5.

## v0.29.5 release (feature/per-mode-settings-2; builds p1 and p2, camera-tested 2026-11-15)

v0.29.4 plus per-mode settings: record 'OM3S' at M+0x3D000 holds one set per C1..C5 and one for P / A / S / M / B (our
4 COLOR slots, the films' saved changes and the camera's 18 COLOR settings x 4). `rc_go` calls `ss_pre` / `ss_post`
around `cm_go`; `rc_put` writes back only the COLORs `ss_post` leaves (`ss_mask`), and its record choice moved to
`rc_rec`; Assign › Set copies the mode now (`ss_asg` from `cm_rec`); Assign › Reset goes through facade entry 19
(`cm_rst`, word 0x60e574c0, stock 0x60b86aaf) and marks the set to be built from the films as built (`ss_rst`); Reset vs
Hold as the camera's 1880+n. No new hooks; no new settings-manager writes. Details: `research/NOTES.md`,
`research/per-mode-settings/PLAN.md`.
- `firmware/VERSION` "v0.29.5 (per-mode settings, tested)", the same length as p2's: main.bin differs only in that
  string, the code-block tag and the built-in GUIDES copy's CRC / tag (checked, 37 bytes). E1479999.BIN 01ea3d14…;
  `patch.py` makes it by default.

## v0.29.4 release (PRs #45, #46 by crombach and #48 by buburun, merged; build t1, camera-tested 2026-11-15)

v0.29.3 plus #45 (dead card save / load code removed), #46 (Picture Mode stars `ed_isdef` / `ed_isd0` / `fl_isdef`,
display fixes, `fl_LVL1` "FILM n*", `pm_save` from `gx_map` at 0x1804) and #48 (`fw_apply` also writes 1632, the stills
Custom WB Kelvin). Details: `research/NOTES.md` ("Picture Mode display, stars and saving", "Film WB: Custom WB Kelvin
lost").
- `firmware/VERSION` "v0.29.4 (PRs 45 46 48, tested)", the same length as t1's: main.bin differs only in that string,
  the code-block tag and the built-in GUIDES copy's CRC / tag (checked, 31 bytes). E1479999.BIN 757e2d39…; `patch.py`
  makes it by default.

## v0.29.3 release (PR #40 by crombach, merged; build d1, camera-tested 2026-11-14)

v0.29.2 plus the remappable Delete button (#37): keycode 14 -> sids 570 (stills) / 1276 (movie), another body's button
settings; the key table and the full-button list move to copies one entry longer (dl_keys / dl_full, ext12); live view's
Delete press goes to dl_lv / dl_fn; hook 0x610ba015 (dl_look, the state block walk's end); the Button Function rows reuse
descriptors 1967 / 1285 with the camera's own trash picture. Details: `research/NOTES.md` ("Delete button remap (#37)").
- `firmware/VERSION` "v0.29.3 (Delete button, tested)", the same length as d1's: main.bin differs only in that string,
  the code-block tag and the built-in GUIDES copy's CRC / tag (checked). E1479999.BIN 1eeb8976…; `patch.py` makes it by
  default; `--release v0.29.2` still makes 00c64cbd….

## v0.29.2 release (fix/custom-modes-films; build k6, camera-tested 2026-11-14)

v0.29.1 plus #41 (custom modes). The camera swaps COLOR 1..4's 18 film settings per shooting mode past the manager;
sx_set runs rc_go at the manager's write of setting 1440 (the end of every mode-dial change, task 165): `cm_go` keeps the
films (P+LIDX) and choice (the 901 value) per group (P / A / S / M / B, C1..C5) in a record at M+0x3B000 ('OM3C' v2),
switches with fl_sw's no-capture flag and re-sets the picture mode through the manager; then `rc_put` writes each
film's 18 settings that differ. Assign / Recall: the facade's entries 18 / 20 (vtable words 0x60e574bc / 0x60e574c4 ->
cm_asg / cm_rcl). Save Settings Hold / Reset: settings 1880..1884. The group: the settings object's mode code (+24),
or the mode dial's position (0xa32d9d0c) when the code is still 0 after a power-on. The Creative Dial memory (dm_turn)
acts only when its position changes. Details: `research/NOTES.md` ("Custom modes and films" .. "k6").
- `firmware/VERSION` "v0.29.2 (camera-tested k6 custom modes)", the same length as k6's name: main.bin differs only in
  that string, the code-block tag and the built-in GUIDES copy's CRC / tag (checked). E1479999.BIN 00c64cbd…; `patch.py`
  makes it by default; `--release v0.29.1` still makes 8bb07ccc….
- Extras (LOOKS.BIN, DEBUG.TXT, photo code kit) copied from v0.29.1 unchanged. LookLab unchanged.

## v0.29.1 release (fix/films-no-card; build n1, camera-tested 2026-11-13)

v0.29 plus one fix (#38): `pr_gate`'s last medium test `bne pr_gout` became `beq pr_go; jmp pr_nmd`; `pr_nmd` (end of
ext12) runs `ub_chk` and, with a valid block in M, goes on to `pr_go` with no card mounted (sd_load's card opens fail; the
Extras and films come from the block, GUIDES / LABELS / TONES from the built-in copies). No block: wait for a card, as
before. ext1 1742 of 1744 B. Details: `research/NOTES.md` ("Films with no card in the camera").
- `firmware/VERSION` "v0.29.1 (tested on camera, n1)", the same length as n1's "v0.29.1-dev (no-card test, n1)": main.bin
  differs only in that string, the code-block tag and the built-in GUIDES copy's CRC / tag (checked). E1479999.BIN
  8bb07ccc…; `patch.py` makes it by default and only DCOLYMP; `--release v0.29` still makes cd99362c….
- Extras (LOOKS.BIN, DEBUG.TXT, photo code kit) copied from v0.29 unchanged. Control Panel unchanged.

## v0.29 release (feature/films-in-camera merged into main; build f2, camera-tested 2026-11-13)

v0.29-beta (below) plus:
- `firmware/VERSION` "v0.29 (camera-tested f2 build)", the same length as f2's name: main.bin differs only in that
  string, the code-block tag and the built-in GUIDES copy's CRC / tag (checked). E1479999.BIN cd99362c…; `patch.py`
  makes it by default (v0.29 sorts after v0.29-beta) and only DCOLYMP.
- Films: the colour-matched standard 20 from main (owner); the beta's signature recipes (v7) are only in the history.
  Release LOOKS.BIN ee3f1bde… (defaultBank, selection 0).
- Control Panel rebuilt from main + the branch (LUT import, the camera's wheel scale, v0.29 wording); spectra tests pass.

## v0.29-beta (branch feature/films-in-camera; build f2, camera-tested 2026-11-13; GitHub pre-release)

Films in camera memory (issue #35; research and design by iancw in #36; details: `research/NOTES.md`, "Camera memory
probe mp1", "Films in camera memory, step 1 (f1)" and "step 2 (f2)").
- Store M: the camera's settings image (RAM 0x62920700, 0x40000 B, two flash slots), written by `0x60063d73` when the
  byte 0xa32bfb32 is 1 (the return to shooting after a menu / Picture Mode, and the power-off); its checksum and load
  cover the whole image; the camera's items end at offset 0x39465. Probe mp1 (`experiment/m-store-probe`) proved a
  tail write survives two battery pulls on the camera.
- The user block (`ub_*`, end of `editor.s`, ext12) at M + 0x3A000, 3,912 B: 'OM3U', version 1, CRC-32, generation, a
  ring of 16 film-set identities (CRC-32 of a LOOKS image's bytes 32..), then the LOOKS / EDITS / BUNDLES images.
  `sd_load` calls `ub_bun` (Extras) and `ub_pfl` (in place of pf_load: films from the block, or from the card when new
  or when there is no block; edits from the block after fl_mk2; then `ub_put`); `ed_trig` calls `ub_save` in place of
  ed_save + fl_save; `lg_pr` calls `ub_try` (a write held back while the camera saves M: busy byte 0xa32a9904, LOCK).
  ed_save, fl_save, pf_save and pf_load are unused now. Format: `docs/FORMATS.md`.
- GUIDES / LABELS / TONES built in: build.py puts them after ext12 in the GX4-proven reserve (0x60f99800..0x60fa26e0)
  and raises the loader's end word 0x60045e9c to 0x60fa3000; `bf_tab` holds their addresses and sizes. editor.ld names
  the camera's file functions OS_FOPEN / OS_FCLOSE / OS_FSEEK / OS_FTELL / OS_FREAD; `fopen` .. `fclose` in editor.s
  wrap them (same frames) and serve the three names from the firmware; the code block links to the wrappers.
- Frames: a function that calls another keeps (0,sp) free (ub_chk / ub_bun / ub_put / vf_new: 20, not 16).
- om-emu: `session_ed1.mjs` `NV_FILE=` (S-NVRAM: native saves, kept between runs), `poweroff`, `pokep:OFF=HEX`, `WLIVE=1`.
- Space after f2: ext12 37,840 B free, ext11 12,128 B, the GX4 reserve 641,312 B after the built-in files; M's tail
  23,623 B free besides the block; GUIDES.BIN (loaded into one malloc block) 3,032 B under 16,448.
- `firmware/VERSION` "v0.29-beta (camera-tested, f2)", the same length as f2's "v0.29-dev (films in camera f2)": main.bin
  differs only in that string, the code-block tag and the built-in GUIDES copy's CRC and tag (checked).
  E1479999.BIN b75ae112…; `patch.py --release v0.29-beta` rebuilds it byte for byte and makes no OM3MOD files.
- Films: the 20 redesigned as signature looks (`spectra/scripts/films.py` SIGNATURE, v7, compared with Wikimedia
  Commons photos); the release's optional LOOKS.BIN b7b6dabb… (the films-v7 test file with the selection at 0).
- Control Panel (on this branch, published with v0.29): the v7 films and v0.29 wording in Install and Export.

## v0.28 release (branch feature/v0.28-halation; build pc1, camera-tested 2026-11-12)

v0.28-alpha (below) plus:
- Photo code (pc1): `ex_live` reads COLOR k's settings (pf_capto) and the camera's WB (1578 / 107) at each half-press
  in the HLS_EVENT task (from lg_pr, and for the first half-press from sd_load's last call `nm_ex`; ext1 is full) into
  ex_rec / ex_rk; `ex_cd1` codes ex_rec when ex_rk == the shot's COLOR, else the LOOKS.BIN record, with split toning
  in v0.26 steps (+54 / +56 v < 0 -> ~v) and the half steps in +63 (bit 0 / 1). ex_code 48 -> 52 B. Camera: 17 photos
  incl. a burst, every setting in the code. Readers: spectra `lookFromPhotoCode`, `firmware/photocode.py`,
  `devkit/photo-code`; spec `docs/PHOTO_CODE.md`.
- Control Panel (spectra): look fields `halation`, `tone_balance`, `film_wb`; split strengths in v0.26 steps with halves;
  firmware choice Fw 28 (default) writes record +39 / +40 to ±7, the half-step code and +57..+62; preview: Tone
  Balance (bend28's u map), the WB mode as daylight gains, Halation ported from `research/halation/model.py`.
- build.py asserts GUIDES.BIN <= 16448 B (one malloc block).
- `firmware/VERSION` "v0.28 (camera-tested, pc1)", the same length as pc1's "v0.28-dev (photo code pc1)": main.bin
  differs only in that string and the code-block tag, GUIDES.BIN only in the tag and its CRC (checked).
  E1479999.BIN d7f13db0…, GUIDES.BIN 8073a978…, LABELS.BIN eac8eb47…; TONES / LOOKS as v0.27.1; photo code kit rebuilt.

## v0.28-alpha (branch feature/v0.28-halation; build g5, camera-tested 2026-11-12; GitHub pre-release)

Details and every test: `research/NOTES.md`, the sections from "v0.28 code space" on.
- Code space: the button-picture area sized to fit (ext12 ~74 KB free); GX4 probe proved the rest of section 6
  (0x60f99800..0x6103f000, not used yet). ext11 rows' pictures moved to ext12.
- Halation (h0..h6): `hl_run` in ext12, a CPU pass after the Soft Focus blend; chroma byte 1 = Cb, byte 3 = Cr; colour
  weight from each cell's mean brightness, daylight fade, two-layer blur (3 + 10 passes). Numbers `firmware/halation.py`,
  exact model `research/halation/model.py` (bit-exact in om-emu). Row HL_IT 0..5 (class 12; h6: its own 0..+5 bar ends and readout rd6), BUNDLES slot
  +30, LOOKS / EDITS record +57.
- Split toning (t1 / t2): strength code v ≥ 0 -> 2v, v < 0 -> −2v − 1 (0..10 half steps), `st_run` `asr 9`; Tone
  Balance row TB_IT (class 13), slot +33, record +58; `research/splittone/model.py` (`bend28`, `strength()`).
- Film WB (w1..w4): record +59..+62 / slot +34..+37 (balanced base-11 pairs: Custom WB Kelvin, WB mode index in table
  0x615d1944); `fw_keep` / `fw_apply` on a film or picture-mode change only (901 is re-sent at each half-press);
  `tw_san` clears +57..+62 only outside −5..5 (w3 lost them at each power-on).
- Blacks / Whites grid (g1..g5): the camera's WB fine-tune screen reused in mode 1 (`gr_mode`), our pictures swapped in
  by `ic_get` (`bwg_swap`, `bwg_ent` in ext12); −7..+7 (`RANGES`, `pf_lo`); left cell drawn by `xb_wbc` mode 1 from
  LABELS.BIN 'WBG1' (plate icon `mkicons.plate_icon`), 0 / 0 -> `zc_tab` (both rows; the list shows only an 82 px strip
  of the 100 x 76 cell, from x 9). Older firmware's sd_check refuses a BUNDLES.BIN with +47 / +48 beyond ±5.
- `firmware/VERSION` "v0.28-alpha, camera-tested build g5", the same length as g5's "v0.28-dev (Blacks / Whites grid
  g5)": main.bin differs from g5 only in that string and the 3-byte code-block tag, GUIDES.BIN only in that tag and its
  CRC (checked). E1479999.BIN 4facce3f…, GUIDES.BIN 84236d92…, LABELS.BIN eac8eb47… (new layout from g2: 'WBG1'
  pictures), TONES.BIN / LOOKS.BIN as v0.27.1.

## v0.27.1 release (build na1, camera-tested 2026-11-11)

- v0.27 minus the SD loader's two hooks (`.hook_hb` 0x60af0fb9, `.hook_hr` 0x60af101c stay stock): no SDLOAD worker,
  no OK-key trigger, no `sdl_poke`. `pr_gate` runs from the half-press hook only, as v0.26.1. The `sdl_*` code stays in
  the build, unreachable. Reason: a sporadic start-up freeze (live view on, nothing else, power switch dead) on v0.27
  and the dial test builds; the suspect is the poke's facade SetValue from HLS_EVENT while the GUI builds the start
  screen (`research/NOTES.md`, "Sporadic power-on hang on v0.27"). Owner: "works much better" after use.
- `firmware/VERSION` left as built ("v0.27-na1 (no auto-load)", shown in CADLOG.TXT) so the release is the tested bytes.
- E1479999.BIN 8c4374d7…, GUIDES.BIN 32f490d1…; LABELS / TONES / LOOKS as v0.27.

## v0.27 release (branch feature/v0.27-buttons; build dr7, camera-tested 2026-11-11)

Details and every test: `research/NOTES.md`, the "v0.27 ..." and "Debug log" sections.
- Arrow keys (ak6): ✥ Direct Function = all four keys run their assigned functions (rules 0x605d9b80 / 0x605d9b94: the
  Direct Function branch dropped); ▲ ◀ rows added to Button Function next to ▶ ▼; ✥ picture 0x7fe2 via `ar_ic`.
- Creative Dial (dr3 / dr7): rows CRT / ART / COLOR / MONO = sids 571 / 54 / 55 / 1966 (other bodies' buttons; 571 on
  1967's validator record), values DV1 3900 + {0 Normal, 1 CRT, 2 ART, 3 COLOR, 4 MONO}. Each position's COLOR choice
  in the unused movie button sids 1958 / 1277 / 1275 / 1284 (PV0 4000 + code: 1..4 COLOR k, 11..30 FILM n), written by
  `dm_rec` from sx_set's SetValue(901). `sx_set` 897 (dial family) -> `dm_turn` (reads only). No mapping at power-on:
  dm_boot (dr3..dr6) hung the camera when the dial was moved while off; the first half-press / dial turn applies it.
- Row pictures (dr2): `mkicons.dial_label` / `value_picture`, ids 0x7fe3..0x7fff via `ar_ic`.
- Body diagrams (dg3): `dg_get` composes ids 0x7fd0..0x7fd8 from the stock pictures 0x3f7b..0x3f83 at run time
  (programs in `firmware/diagrams.py`, no camera graphics stored): copies the stock type-11 stream word by word and
  re-encodes only each row's changed span. 0.6–1.3 M instructions per picture.
- EXIF (ex1 / dr4): `.hook_ex` 0x60457578 (per-shot fill) -> `ex_hook`: ImageDescription (block +0x5a8, 32 B) =
  "FILM n Name"; UserComment (+3972) = "Caduceus FILM n Name om3.1.<43>" (`ex_cd1`: the 64-byte LOOKS record, nibbles,
  base64url). Spec `docs/PHOTO_CODE.md`; readers `firmware/photocode.py`, `spectra/src/om3.ts`, `devkit/photo-code/`.
- Debug log (dl7): section 6 loaded to 0x60f99800 (loader word 0x60045e9c, GX3 space), `.ext12` at 0x60f59800;
  `lg_pr` around `ed_trig`; on when `OM3MOD/DEBUG.TXT` exists at the first event of a power-on; `CADLOG.TXT` always
  4096 B (the camera's fopen "w" does not truncate). Build name from `firmware/VERSION` (this build:
  "v0.27-dev (dial modes 5, photo code 2)", kept so the release is the camera-tested bytes).
- Firmware `E1479999.BIN` 07032d36…, `GUIDES.BIN` 99473777… (13248 B); `LABELS.BIN` / `TONES.BIN` as v0.26.2;
  `LOOKS.BIN` b03b895a… (Gold 200 / CineStill 800T split on Highlights, from the Control Panel's defaults, fw 26). Optional release extras: `DEBUG.TXT`, `caduceus-om3-photo-code-kit.zip` (attached by the releases workflow).

## v0.26.2 release (branch feature/v0.26.2-sdload-ff; build sd4, camera-tested 2026-11-09)

- SD loader (from fernandezk26's fork, `sdl_*`): task SDLOAD polls and wakes HLS_EVENT, which runs `pr_gate`; hooks
  `.hook_hb` 0x60af0fb9 / `.hook_hr` 0x60af101c; `nm_load` moved to ext11. `sdl_poke` re-writes setting 2197 + k after
  the load so live view and the labels are rebuilt. Emulator runs need `OM_WORKER_ENTRY` (= `sdl_worker_entry`).
- EDITS.BIN: `sd_san` on save, `tw_san` on read (strengths sign-extended; +57..+62 cleared, +63 on films).
- SCP dials: table 0x615384b4 entry 5 -> `fl_scr` (24 records); `fl_scw` (`.hook_scw` 0x61157d30) and `fl_stw`
  (`.hook_stw` 0x6128b1d3) force the cell / title to redraw after a film step inside one COLOR.
- Shooting screen: ic_get sends 15706..15713 (the plain and the '*' "COLOR n" pictures) to `fl_lvp`.
- Grain (xblock, "rj1"): only a COLOR job (job+5352 = 11) touches `xb_S` / `xb_tx` / `xb_sw`; `xb_dev` (attached case)
  and `xb_sel2` also require request key 11. A RAW+JPEG shot runs a second, key-2 job (3200 x 2400).
- Firmware `E1479999.BIN` 4add99d3…, `GUIDES.BIN` 92b67919… (13248 B); `LABELS.BIN` / `TONES.BIN` / `LOOKS.BIN` as
  v0.26.1. Space: ext11 65392 of 65536, ext4 1588 of 1776. Control Panel unchanged.

## v0.26.1 release (branch feature/v0.26.1-wb7; build wb7, camera-tested 2026-11-09)

- `pf_lo` record +37 / +38 (A-B / G-M) −7 instead of −5: `pf_load`'s range check refused the whole `LOOKS.BIN` for a
  WB byte past ±5. The camera's own WB row and `wb_get` were already ±7.
- Firmware `E1479999.BIN` dec03d2f…, `GUIDES.BIN` d2476a54… (paired: differs from v0.26's only in its CRC and
  firmware check bytes), `LABELS.BIN` / `TONES.BIN` as v0.26. Optional `LOOKS.BIN` 26998eeb… = the tuned 20 (fw 26
  export; equal to the fw 25 export, as no film goes past ±5).
- Control Panel: fw 26 "v0.26.1 or later" (the default), `wbMax(fw)`: ±7 for 26, ±5 before (clamped, with a note).

## v0.26 release (branch feature/v0.26-split-tone; build sp4, camera-tested 2026-11-09)

- **Split toning engine** (`st_run`, ext11): the tone hook's exit jumps to it (`jmp st_run`, back via `tone_next`). It
  bends the job's R / G / B gamma tables in place (O+1252 / 1892 / 2532: 256 + 64 entries, 12-bit):
  t' = t + ((Ks·ws + Kh·wh) >> 8), ws = ((t·s>>12)·s)>>12, wh = ((t·t>>12)·s)>>12, s = 4095 − t, with a running max so
  each curve keeps rising (main and fine parts separately). K = `st_k`[colour] × strength (12 colours, 4.8 Cb / Cr
  units per step at the peak). Gates: request key 11 (or 12 with +1731 = 0); the copier pointers O+3172 / 3176 / 3180
  equal the tables; the profile from getter 63153; a strength set; R = G = B (no double bend). `ST_STILL 0`: no
  still-only gate, so live view is toned too (camera-tested sp4).
- **Look bytes:** slot +55 Shadows colour 0..11, +56 strength −5..5, +57 / +58 Highlights. `LOOKS.BIN` record
  +53..+56 (`pf_lo` / `pf_bt` pairs 53,31 .. 56,34; `pf_bt` moved to ext3). BUNDLES range table 'sh_col', 'sh_str',
  'hl_col', 'hl_str'. `ed_isdef` reads the strengths (+56, +58), not the colours; `e_rst` clears +0..58.
- **Wheel pages:** axes 5 (Shadows) and 6 (Highlights); INFO cycle Luminance → 5 → 6 → Color. `tn_get` / `tn_set` /
  `tn_poly` (ext11) sit in front of `ed_get` / `ed_set` / `ed_poly`; `tn_set` zeroes the colour with the strength.
  Guides from `OM3MOD/TONES.BIN` ('OM3S', 8380 B, loaded at the half-press by `tg_load`; `tg_sel` for pages 5 / 6;
  `gd_sel` resets the descriptor first). The dial label stays the camera's; `LABELS.BIN` is v0.25's (27 labels).
- **Fix (also in v0.25):** after a drive-mode change, `sc_cap` captured the drive screen's layer-456 holder as the WB
  grid's (crash at `gr_is` with a0 = 0x20041001 when a COLOR was opened). `gx_map`'s exit stores the next GUI state in
  `gr_st`; `sc_cap` captures only when it is 0x0418 (Picture Mode).
- Firmware `E1479999.BIN` 34df5bf6…, `GUIDES.BIN` 1189c811…, `LABELS.BIN` d6c1b4ab…, `TONES.BIN` a5cd04e9…; ext11
  63904 of 65536, ext10 full. Optional `LOOKS.BIN` e742c70b… = the Control Panel's standard 20 (fw 25 export; the fw 24
  export of the same bank is v0.25's b7e4262a…). `patch.py` copies `TONES.BIN`; the release workflow attaches it.
- **Control Panel:** split toning wheels (`src/split.ts`, same `st_k` table), saved with "v0.26 or later" (fw 25, the
  default now); OM-3 only from 2026-11-09.

## v0.25 release (branch feature/v0.25-fast-grain; build fx3, camera-tested 2026-11-08)

Full trail: `research/NOTES.md` ("Grainy Film's grain path in the firmware", ft1..ft9, rc1..rc2c; "WB grid again",
wbg1..3, bw1 reverted; "v0.25 fixes", fx1..fx3; "The camera's 20 film sims"), decoded camera logs
`research/grain/fg3_logs.txt`.

- **Texture:** for a COLOR still with Grain, `xb_tex` gets Grainy Film's grain texture object (0x604cd921, the cached
  texture builder, with Grainy Film's 6-byte parameter block) into job+8324; the stock clean-up 0x604b9cd9 releases it.
- **Work list:** `.hook_wl` (0x604b8d91, the builder's key read) -> block +136 `xb_wl` (S at the builder's (4,sp)):
  makes the texture there (the list is built before the set-up) and answers Grainy Film II's key 0x01020068 for the
  list pick only (handler 0x604b8ddc: development with the texture hook 0x604bc0cf, then the effect as its own
  stage-0x0101 pass). The job keeps key 11, so the colours stay COLOR's. Not with Glow / Clarity + Frame together.
- **Development:** `xb_dev` (s_cl) re-attaches the texture (+780 descriptor, +12 = 0x0100) and answers combiner 1;
  `.hook_sel2` (0x60504b5d, the combiner set-up's own selector call) -> block +120 answers combiner 1 there too;
  `.hook_c1e` (0x605053cc, end of combiner 1's set-up) -> block +128 `xb_c1e` puts COLOR's chroma gains back (+96 =
  0x04000400, +100 = 1024; Grainy Film's 1024 / 0 = its black and white), the texture gain (+148: Low 448, Med 832,
  High 1280) and the Y offset (+180 low half = -0.102 x gain: the texture is not zero-mean).
- **Set-up:** `.hook_su` (0x604b7730) -> block +112 `xb_su` (marks a texture made earlier, or makes it).
- **Rows** (`pm_list` 111, 5397, 8, 5398, Blk, Wht, WB, 7, NR, VigFix, 5399 Shading, Glow, 5400 Grain): Glow (GL_IT,
  slider class 9, slot +49; the row shows the slot negated: + Glow, − Clarity); Shading (5399) back, its readout picture
  16244 redrawn 6 px lower (`sh_build`). Frame row removed; Art Effects off (`XB_ART 0`: the Art Effect reads as 0).
- **WB row** (AB_IT, class 11, one row for A-B / G-M): the camera's 2-D control (scene 498 captured by `sc_cap`
  0x610cdf05; `gr_upd` / `gr_pub` property 256 / `gr_ref` from `pu_hook` 0x611d04ec) shows the dot; `pm_ev`
  (0x6125becc) opens GUI state 0x0408 (the camera's WB fine-tune screen) for OK / left / right / dials; `gr_id` maps
  the screen's ids 1580..1605 to the look's slot +26 / +27; `gx_map` (0x610f6016) leaves it (MENU back to our row).
  Left cell WB± over "A2.G1": `wb_draw` (SL_VAL class 11) -> block +144 `xb_wbc`, glyphs in LABELS.BIN v3 'WBG1'.
- **Fixes:** `gd_set`'s `call gd_sel` had no return-address slot (overwrote its saved a2, so the half-press save
  stopped once the editor was used): settings and the film choice are kept over power off now; the same slot fix in
  `gr_upd` / `gr_pub` / `gr_ref` / `gr_now` / `wb_draw` / `sh_build` and the facade's `gr_id` calls. The editor's
  first use no longer clears DIRTY. Row memory (setting 2148): Picture Mode opens on its top row.
- **Fallback:** the CPU grain (xb_gs) stays for the case the texture cannot be made (no Art Effects remain to need it).
- Firmware `E1479999.BIN` db189ca6…, `GUIDES.BIN` 1edf66bd… (16308 of 16448 B), `LABELS.BIN` d6c1b4ab… (v3, 12160 B).
  ext11 ~62.4 of 64 KB. Optional `LOOKS.BIN` b7e4262a… = the Control Panel's standard 20 (fw 24 export).
- **Control Panel:** one list FILM 1–20 (`renderBank`), the 20 films first in the film browser (`CAMERA_FILMS`, from
  `films.py` `CAMERA`), `defaultBank` = the 20; export "v0.25 or later" (fw 24: Shading kept, Art Effect 0).

## v0.24.1 (branch hotfix/v0.24.1; camera-tested 2026-11-08)

v0.24 (below) with two changes; v0.24 itself was withdrawn and `releases/v0.24` removed.

- **Reboot fix (`firmware/src/xblock.s`, `XB_SHG 0`):** film test 11 made `xb_cap` call the settings getter `AGET`
  (0x603f039d) for Shading (setting 911 + k) while the photo is taken; with Film Grain High that rebooted the camera
  (the fg1 log showed the COLOR mark but no development request). The check is now behind `.if XB_SHG` and off, so the
  grain route is v0.22's again (camera-tested: High no longer reboots).
- **Shading row hidden (`firmware/src/editor.s`, `pm_list`):** 5399 left out of the Picture Mode rows (Shading with
  the camera-route grain gives a mono photo: combiner 33 in its MONO set-up). Films still load their record `+43` into
  setting 912 + k; the Control Panel writes 0 there for "v0.24.1 or later" (`profilesBin` fw 23).
- Firmware `E1479999.BIN` 6fbc80b8…, `GUIDES.BIN` 112e8f93… (7 bytes differ from the GUIDES-only hotfix: code
  addresses after `pm_list` moved by one word), `LABELS.BIN` unchanged.

## v0.24 films in the Picture Mode list (branch feature/v0.24-film-list; camera-tested 2026-11-08)

Includes the v0.23 Picture Mode rows (never released alone). Full trail: `research/NOTES.md` ("Picture-mode sliders",
"v0.24 film list", film tests 1–12).

- **List:** setting 901 (the COLOR position) gets 24 value records (`fl_rec`: COLOR 1–4, then film values FV0 + j,
  j = 0..19); item 111's three picture lists point at `fl_l0/1/2` (titles, left cell, strip). Film j sits on COLOR
  k = j / 5 as look n = j % 5 + 1 (P+LIDX+k). Facade GetValue/SetValue/selectable go through `fl_get` / `fl_set` /
  `fl_sel`; only the list builder (0x611b32ae) and the row's left cell (0x611d08f4) see the film value, everything
  else sees COLOR k.
- **Pictures:** our own, drawn by the camera from packed parts (`fl_rc` with layouts `fl_L0/1/2`: 100 × 76 list cell,
  "FILM*", 82 × 62 left cell; `fl_sp` with `fl_LS` 160 × 48 quick menu and `fl_LVL` 96 × 44 shooting screen,
  ids 15746..15753 / 15706..15709 via `fl_scp` / `fl_lvp`); `firmware/mkicons.py` is the reference, byte-identical in
  emulator dumps. Titles: string hook `fl_tt` (2755/2756/2757/4769) and `fl_pm` (string 203 on GUI 0x0418).
- **Changes kept:** `fl_sw` captures what COLOR k leaves (own settings record 20 + k, or film j) into the EDITS.BIN
  image (P+TORG) and loads the new one (saved changes if valid, else as built). `fl_save` writes `EDITS.BIN` at the
  half-press (format: FORMATS.md).
- **Resets:** reset table `fl_rtab` (stock 8 + 20 films, rows = 5397 only); `xb_lkh` (code block): OK held on a film
  (0xf881) or on its wheel (0x903e) = the film as built (skip-capture flag, SetValue(901, film)); the wheel then
  re-reads its children (e_lk). `.hook_rsp` 0x611c3cb5 -> `rs_pos`: the strip keeps its scroll after a reset.
- **`*`:** `fl_pmod` (stock "COLOR changed?" 0x6129ba07): COLOR k with a film -> its own flag, the row check
  (return 0x611d1837) -> `fl_live`; `fl_isdef` (7 "is at default" sites): the 18 settings and our own rows
  (GRB..GMB via `fl_xr`) against the film as built.
- **Wheel:** stock order (Color → Color All → Hue → Luminance); W_FILM / W_EXTRAS / W_SALL / W_SONE / W_HSL = 0
  (films tests 7–11 code kept, switched off). The Luminance guide is GUIDES.BIN stream 2; the hidden Film page's guide
  stream is left out (16 KB loader limit).
- **Effects:** XB_FX 0 in xblock.s: Glow / Clarity and Art Effect read 0 where they act. Grain: camera route (key 12)
  unless the COLOR's Shading (setting 912 + k) is not 0, then the CPU route (Shading + key 12 = monochrome, owner test).
- Space: ext11 (proven 64 KiB) ~60.9 KB used; GUIDES.BIN 14200 B of the 16448 B malloc cap.

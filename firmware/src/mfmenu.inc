/* MF Assist + Computational Modes (Cyber Card & Film Filter) custom menu settings (Test 32):
 *   AF -> 7. MF -> MF Assist (mode 0x11a, 0x6158f15c):
 *     MFB + 0 (0x7d80): Split-Image Focus ("分像对焦") 0 = 关, 1 = 开 (default 1)
 *     MFB + 1 (0x7d81): MF Focus Offset   ("合焦微调") 0..10 -> -5..+5 (default 5 = 0)
 *   Cam2 -> 1. Computational Modes (0x61587bd0 / 0x61529544 / 0x6150fcb0):
 *     MFB + 2 (0x7d82): Cyber Card        ("图卡")     0 = 关, 1..5 = 卡1..卡5 (default 0)
 *     MFB + 3 (0x7d83): Cyber Card Pos    ("图卡位置") 0 = 左下, 1 = 居中, 2 = 右下 (default 2)
 *     MFB + 4 (0x7d84): Cyber Card Prev   ("图卡预览") 0 = 关, 1 = 开 (default 1)
 *     MFB + 5 (0x7d85): Film Filter       ("滤镜选择") 0 = 全部开, 1..20 = toggle FILM 1..20
 *     MFB + 6 (0x7d86): Shift Mosaic      ("位移扩幅") 0 = 关, 1 = 3张XPan, 2 = 4张APS-C (default 0)
 *     MFB + 7 (0x7d87): Manual Wind       ("手动过片") 0 = 关, 1 = 开 (default 0)
 *     MFB + 8 (0x7d88): UI Theme          ("显示风格") 0 = 标准配色, 1 = 经典黑红 (default 0)
 *     MFB + 9 (0x7d89): Viewfinder HUD    ("取景显示") 0 = 标准, 1 = 曝光+张数, 2 = 仅曝光, 3 = 光学亮线 (default 0)
 *     MFB + 10(0x7d8a): Film Filter       ("胶卷滤镜") 0 = 关, 1 = 开 (default 1; synced with Film Box & Picture Mode)
 *     MFB + 11(0x7d8b): E-Shutter Sound   ("电子快门音") 0 = 关, 1..3 = 音效1..3 (default 0)
 *     MFB + 12(0x7d8c): E-Shutter Volume  ("快门音量") 0..5 -> 1..6 (default 3 = level 4)
 * Persisted in unused tail of settings store M at M + 0x3C100 ('OM3M', CRC-32). */
 .set MFB, 0x7d80
 .ifdef OM3_AIRDROP
 .set MF_N, 14
 .else
 .set MF_N, 13
 .endif
 .set MF_C, 0x6295c800            /* M image 0x62920700 + 0x3C100 */
 .set MF_U, 0xa295c800
 .set MF_MAGIC, 0x4d334d4f        /* "OM3M" */
 .set MF_VER, 14
 .set MF_LEN, 100                 /* +0..+48 settings, +52..+68 shift snap, +72 filmen, +76 prev_fam(897), +80 prev_pm(111), +84 last_slot(1..20), +88 date back, +92 esnd(0..3), +96 evol(0..5) */

 .set ST_MF_SPLIT, 0x7f70         /* "分像对焦" */
 .set ST_MF_OFS,   0x7f71         /* "合焦微调" */
 .set ST_MF_V0,    0x7f72         /* "-5" .. "+5" (11 strings: 0x7f72 .. 0x7f7c) */
 .set ST_MF_CARD,  0x7f7d         /* "图卡" */
 .set ST_MF_POS,   0x7f7e         /* "图卡位置" */
 .set ST_MF_C1,    0x7f7f         /* "卡1" .. "卡5" (5 strings: 0x7f7f .. 0x7f83) */
 .set ST_MF_P0,    0x7f84         /* "左下", "居中", "右下" (3 strings: 0x7f84 .. 0x7f86) */
 .set ST_MF_PREV,  0x7f87         /* "图卡预览" */
 .set ST_MF_FL,    0x7f88         /* "滤镜选择" */
 .set ST_MF_FLALL, 0x7f89         /* "全部开" */
 .set ST_MF_SHIFT, 0x7f8a         /* "位移扩幅" */
 .set ST_MF_SX3,   0x7f8b         /* "3张XPan" */
 .set ST_MF_SX4,   0x7f8c         /* "4张APS-C" */
 .set ST_MF_WIND,  0x7f8d         /* "手动过片" */
 .set ST_MF_THEME, 0x7f8e         /* "显示风格" */
 .set ST_MF_TH0,   0x7f8f         /* "标准配色" */
 .set ST_MF_TH1,   0x7f90         /* "经典黑红" */
 .set ST_MF_HUD,   0x7f92         /* "取景显示" */
 .set ST_MF_HUD0,  0x7f93         /* "标准" */
 .set ST_MF_HUD1,  0x7f94         /* "曝光+张数" */
 .set ST_MF_HUD2,  0x7f95         /* "仅曝光" */
 .set ST_MF_HUD3,  0x7f96         /* "光学亮线" */
 .set ST_MF_FILMEN,0x7f97         /* "胶片滤镜" */
 .set ST_MF_ESND,  0x7f98         /* "电子快门音" */
 .set ST_MF_ES1,   0x7f99         /* "音效1" */
 .set ST_MF_ES2,   0x7f9a         /* "音效2" */
 .set ST_MF_ES3,   0x7f9b         /* "音效3" */
 .set ST_MF_EVOL,  0x7f9c         /* "快门音量" */
 .set ST_MF_EV1,   0x7f9d         /* "1" .. "6" (6 strings: 0x7f9d .. 0x7fa2) */
 .ifdef OM3_AIRDROP
 .set ST_MF_ADBTN, 0x7fa3         /* "Wi-Fi 按钮" */
 .set ST_MF_ADB0,  0x7fa4         /* "AirDrop" */
 .set ST_MF_ADB1,  0x7fa5         /* "原版Wi-Fi" */
 .set ST_MF_S_END, 0x7fa6         /* end of static table mf_strs */
 .set ST_MF_FLCNT, 0x7fa6         /* dynamic "NN/20" enabled count */
 .set ST_MF_FL0,   0x7fa7         /* dynamic "[开] 1:Name" .. "[关] 20:Name" (20 strings: 0x7fa7 .. 0x7fba) */
 .set ST_MF_END,   0x7fbb
 .else
 .set ST_MF_S_END, 0x7fa3         /* end of static table mf_strs */
 .set ST_MF_FLCNT, 0x7fa3         /* dynamic "NN/20" enabled count */
 .set ST_MF_FL0,   0x7fa4         /* dynamic "[开] 1:Name" .. "[关] 20:Name" (20 strings: 0x7fa4 .. 0x7fb7) */
 .set ST_MF_END,   0x7fb8
 .endif

 .macro MFCHK to                  /* d0 in MFB..MFB+MF_N-1 -> jmp \to (flags only) */
 cmp MFB,d0
 bcs 78f
 cmp MFB + MF_N,d0
 bcc 78f
 jmp \to
78:
 .endm

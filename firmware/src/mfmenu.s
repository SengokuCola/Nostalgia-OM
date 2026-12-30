/* ---- Native-aligned custom menu tables (MFB+0..MFB+9) ----
 * Virtual setting IDs MFB+0..MFB+9 placed in their native OM-3 stock menu homes:
 *   AF -> 7. MF -> 手动辅助对焦 (mode 0x11a):
 *     MFB+0 (0x7d80): 分像对焦 (0=关, 1=开)
 *     MFB+1 (0x7d81): 合焦微调 (0..10 -> -5..+5)
 *   Cam1 -> 2. 影像风格/WB (page 0xcc):
 *     MFB+10(0x7d8a): 胶卷滤镜 (0=关, 1=开; 双向联动胶卷盒开关与原厂照片模式)
 *     MFB+5 (0x7d85): 滤镜选择 (0=全部开, 1..20=toggle FILM 1..20 in MF_CFG_FLMASK)
 *   Cam1 -> 7. 驱动模式 (page 0xd1):
 *     MFB+7 (0x7d87): 手动过片 (0=关, 1=开)
 *   Cam2 -> 1. 计算拍摄模式 (page 0xd3):
 *     MFB+6 (0x7d86): 位移扩幅 (0=关, 1=3张XPan, 2=4张APS-C)
 *   Cam2 -> 2. 其它拍摄功能 (page 0xd4):
 *     MFB+2 (0x7d82): 图卡     (0=关, 1..5=卡1..卡5)
 *     MFB+3 (0x7d83): 图卡位置 (0=左下, 1=居中, 2=右下)
 *     MFB+4 (0x7d84): 图卡预览 (0=关, 1=开)
 *   Gear -> 4. 信息 (page 0xe9, alongside EVF类型 / 信息设定):
 *     MFB+8 (0x7d88): 显示风格 (0=标准配色, 1=经典黑红)
 *     MFB+9 (0x7d89): 取景显示 (0=标准, 1=曝光+张数, 2=仅曝光, 3=光学亮线) */

.section .ext13,"ax"

/* mf_sync: update uncached MF_CFG_* mirrors + UI CLUT theme (leaf, uses d0,d1,a0,a1). */
mf_sync:
 mov (mf_ram + 12),d0
 mov d0,(MF_CFG_SPLIT)
 mov (mf_ram + 16),d0
 mov d0,(MF_CFG_OFS)
 mov (mf_ram + 20),d0
 mov d0,(MF_CFG_CARD)
 mov (mf_ram + 24),d0
 mov d0,(MF_CFG_POS)
 mov (mf_ram + 28),d0
 mov d0,(MF_CFG_PREV)
 mov (mf_ram + 32),d0
 mov d0,(MF_CFG_FLMASK)
 mov (mf_ram + 36),d0
 mov d0,(MF_CFG_SHIFT)
 mov (mf_ram + 40),d0
 mov d0,(MF_CFG_WIND)
 cmp 0,d0
 bne 1f
 clr d0
 mov d0,(WL_NEED)
 mov d0,(WL_TICKS)
1:
 mov (mf_ram + 44),d0
 mov d0,(MF_CFG_THEME)
 mov (mf_ram + 48),d0
 mov d0,(MF_CFG_HUD)
 mov (mf_ram + 72),d0
 mov d0,(MF_CFG_FILMEN)
 mov (mf_ram + 88),d0
 mov d0,(MF_CFG_DATE)
 mov (mf_ram + 92),d0
 mov d0,(MF_CFG_ESND)
 mov (mf_ram + 96),d0
 mov d0,(MF_CFG_EVOL)
 mov (FB_LAST),d0
 cmp 0,d0
 bne 11f
 mov (mf_ram + 84),d0
 cmp 1,d0
 bcs 11f
 cmp 21,d0
 bcc 11f
 mov d0,(FB_LAST)
11:
 mov (MF_CFG_THEME),d0
 mov (UI_PAL_CUR),d1
 cmp d1,d0
 beq 9f
 cmp 2,d0
 bcs 2f
 clr d0
2:
 mov d0,(UI_PAL_CUR)
 /* Custom OSD1 HUD owns its own private 32-entry hardware palette; never recolor stock Genifa CLUT
  * (eliminates boot-time "green-turned-red stock UI" before custom HUD activates). */
 clr d0
 mov d0,(FB_CACHE)
 mov d0,(FB_CACHE + 4)
 mov d0,(FB_CACHE + 12)
 mov d0,(FB_CACHE + 16)
 mov d0,(HUD_PAINTED_KEY)
 mov d0,(HUD_BASE_ID)
 mov d0,(UI_MATRIX_OPEN)
 mov 1,d0
 mov d0,(fs_map_dirty + 0x40000000)
9:
 ret [],0

/* mf_ld: `call mf_ld,[d2,d3,a2,a3],20`: load 'OM3M' record from M into mf_ram once
 * per power-on. Validate the saved version's exact size and CRC before migration. */
mf_ld:
 movbu (mf_ok),d0
 cmp 0,d0
 bne 9f
 mov 1,d0
 movbu d0,(mf_ok)
 mov MF_C,a3
 mov (a3),d0
 cmp MF_MAGIC,d0
 bne 8f
 movhu (4,a3),d0
 movhu (6,a3),d2
 cmp MF_VER,d0
 bne 80f
 cmp MF_LEN,d2
 bne 8f
 bra 82f
80:
 cmp 13,d0
 bne 85f
 cmp 92,d2
 bne 8f
 bra 82f
85:
 cmp 12,d0
 bne 83f
 cmp 88,d2
 bne 8f
 bra 82f
83:
 cmp 11,d0
 bne 8f
 cmp 72,d2
 bne 8f
82:
 mov -1,d0
 mov a3,a0
 add 12,a0
 mov d2,d1
 add -12,d1
 call sd_crc,[d2,d3],12
 not d0
 mov (8,a3),d1
 cmp d1,d0
 bne 8f
 clr d0
 mov d0,(mf_ram + 88)             /* v11/v12 have no date back. Always migrate with it off. */
 mov d0,(mf_ram + 92)             /* v11..v13 have no e-shutter sound: migrate with it off. */
 mov 3,d0
 mov d0,(mf_ram + 96)             /* default e-shutter volume = 3 (level 4/6). */
 mov mf_ram,a0
 mov a3,a1
 mov d2,d1
 call ub_cpy,[],0
 cmp 72,d2
 bne 81f
 mov 1,d0
 mov d0,(mf_ram + 72)             /* filmen = 1 */
 mov 898,d0
 mov d0,(mf_ram + 76)             /* prev_fam = 898 (Standard) */
 mov 2,d0
 mov d0,(mf_ram + 80)             /* prev_pm = 2 (Natural) */
 mov 1,d0
 mov d0,(mf_ram + 84)             /* last_slot = 1 */
 clr d0
 mov d0,(mf_ram + 92)             /* esnd = 0 (关) */
 mov 3,d0
 mov d0,(mf_ram + 96)             /* evol = 3 (音量4) */
81:
 mov (mf_ram + 88),d0
 cmp 2,d0
 bcs 84f
 clr d0
 mov d0,(mf_ram + 88)
84:
 mov (mf_ram + 92),d0
 cmp 4,d0
 bcs 86f
 clr d0
 mov d0,(mf_ram + 92)
86:
 mov (mf_ram + 96),d0
 cmp 6,d0
 bcs 87f
 mov 3,d0
 mov d0,(mf_ram + 96)
87:
 mov (mf_ram + 12),d0
 cmp 2,d0
 bcs 1f
 mov 1,d0
 mov d0,(mf_ram + 12)
1:
 mov (mf_ram + 16),d0
 cmp 11,d0
 bcs 2f
 mov 5,d0
 mov d0,(mf_ram + 16)
2:
 mov (mf_ram + 20),d0
 cmp 6,d0
 bcs 3f
 clr d0
 mov d0,(mf_ram + 20)
3:
 mov (mf_ram + 24),d0
 cmp 3,d0
 bcs 4f
 mov 2,d0
 mov d0,(mf_ram + 24)
4:
 mov (mf_ram + 28),d0
 cmp 2,d0
 bcs 5f
 mov 1,d0
 mov d0,(mf_ram + 28)
5:
 mov (mf_ram + 32),d0
 and 0x000fffff,d0
 cmp 0,d0
 bne 6f
 mov 0x000fffff,d0
6:
 mov d0,(mf_ram + 32)
 mov (mf_ram + 36),d0
 cmp 3,d0
 bcs 70f
 clr d0
 mov d0,(mf_ram + 36)
70:
 mov (mf_ram + 40),d0
 cmp 2,d0
 bcs 71f
 clr d0
 mov d0,(mf_ram + 40)
71:
 mov (mf_ram + 44),d0
 cmp 2,d0                        /* retired theme 2 migrates to stock */
 bcs 72f
 clr d0
 mov d0,(mf_ram + 44)
72:
 mov (mf_ram + 48),d0
 cmp 4,d0
 bcs 73f
 clr d0
 mov d0,(mf_ram + 48)
73:
 mov (mf_ram + 72),d0
 cmp 2,d0
 bcs 74f
 mov 1,d0
 mov d0,(mf_ram + 72)
74:
 mov (mf_ram + 76),d0
 cmp 898,d0
 beq 75f
 cmp 899,d0
 beq 75f
 cmp 900,d0
 beq 75f
 cmp 988,d0
 beq 75f
 mov 898,d0
 mov d0,(mf_ram + 76)
 mov 2,d0
 mov d0,(mf_ram + 80)
75:
 mov (mf_ram + 84),d0
 cmp 1,d0
 bcs 76f
 cmp 21,d0
 bcs 7f
76:
 mov 1,d0
 mov d0,(mf_ram + 84)
 bra 7f
8:
 mov mf_ram,a0
 mov MF_LEN,d1
 call ub_zero,[],0
 mov 1,d0
 mov d0,(mf_ram + 12)             /* split  = 1 (开) */
 mov 5,d0
 mov d0,(mf_ram + 16)             /* ofs    = 5 (0) */
 clr d0
 mov d0,(mf_ram + 20)             /* card   = 0 (关) */
 mov 2,d0
 mov d0,(mf_ram + 24)             /* pos    = 2 (右下) */
 mov 1,d0
 mov d0,(mf_ram + 28)             /* prev   = 1 (开) */
 mov 0x000fffff,d0
 mov d0,(mf_ram + 32)             /* flmask = all 20 films ON */
 clr d0
 mov d0,(mf_ram + 36)             /* shift  = 0 (关) */
 mov d0,(mf_ram + 40)             /* wind   = 0 (关) */
 mov d0,(mf_ram + 44)             /* theme  = 0 (标准配色 / 原厂 UI) */
 mov d0,(mf_ram + 48)             /* hud    = 0 (标准) */
 mov 1,d0
 mov d0,(mf_ram + 72)             /* filmen = 1 (开) */
 mov 898,d0
 mov d0,(mf_ram + 76)             /* prev_fam = 898 (Standard) */
 mov 2,d0
 mov d0,(mf_ram + 80)             /* prev_pm  = 2 (Natural) */
 mov 1,d0
 mov d0,(mf_ram + 84)             /* last_slot = 1 */
 clr d0
 mov d0,(mf_ram + 92)             /* esnd = 0 (关) */
 mov 3,d0
 mov d0,(mf_ram + 96)             /* evol = 3 (音量4) */
7:
 call mf_sync,[],0
 /* Reconcile initial FB_OFF with live Picture Mode family on boot */
 mov (MF_CFG_FILMEN),d0
 cmp 0,d0
 bne 77f
 mov 32,d0
 mov d0,(FB_OFF)
 bra 78f
77:
 clr d0
 mov d0,(FB_OFF)
78:
 mov 897,d0
 call fb_setting,[],4
 cmp 901,d0
 beq 9f
 mov d0,d2
 cmp 898,d2
 beq 79f
 cmp 899,d2
 beq 79f
 cmp 900,d2
 beq 79f
 cmp 988,d2
 bne 9f
79:
 mov d2,(mf_ram + 76)
 mov 111,d0
 call fb_setting,[],4
 cmp 11,d0
 beq 9f
 mov d0,(mf_ram + 80)
 mov 32,d0
 mov d0,(FB_OFF)
 clr d0
 mov d0,(mf_ram + 72)
 mov d0,(MF_CFG_FILMEN)
9:
 ret [d2,d3,a2,a3],20

/* mf_wr: `call mf_wr,[d2,d3,a2,a3],20`: write mf_ram -> M (both aliases) + UB_DIRTY. */
mf_wr:
 mov MF_MAGIC,d0
 mov d0,(mf_ram)
 mov MF_VER,d0
 movhu d0,(mf_ram + 4)
 mov MF_LEN,d0
 movhu d0,(mf_ram + 6)
 mov -1,d0
 mov mf_ram + 12,a0
 mov MF_LEN - 12,d1
 call sd_crc,[d2,d3],12
 not d0
 mov d0,(mf_ram + 8)
 clr d0
 call LOCK,[d2],8
 mov d0,d3
 movbu (UB_BUSY),d0
 cmp 0,d0
 bne 8f
 mov MF_C,a0
 mov mf_ram,a1
 mov MF_LEN,d1
 call ub_cpy,[],0
 mov MF_U,a0
 mov mf_ram,a1
 mov MF_LEN,d1
 call ub_cpy,[],0
 mov 1,d0
 movbu d0,(UB_DIRTY)
 clr d0
 movbu d0,(mf_pend)
 mov d3,d0
 call UNLOCK,[d2],8
 bra 9f
8:
 mov 1,d0
 movbu d0,(mf_pend)
 mov d3,d0
 call UNLOCK,[d2],8
9:
 ret [d2,d3,a2,a3],20

/* mf_get <- sl_get (CALLS: d0 id, a0 facade, a1 out != 0, MDR return) -> (a1) val, d0 0 */
mf_get:
 add -16,sp
 mov a1,(4,sp)
 mov d0,(12,sp)
 mov mdr,d0
 mov d0,(8,sp)
 call mf_ld,[d2,d3,a2,a3],20
 mov (12,sp),d0
 exthu d0
 add -MFB,d0
 cmp 5,d0                         /* MFB+5 (滤镜选择): always report 0 so CP row shows ST_MF_FLCNT ("NN/20") */
 bne 10f
 clr d0
 bra 2f
10:
 cmp 10,d0                        /* MFB+10 (胶卷滤镜): live sync with Picture Mode & Film Box */
 bne 11f
 call mf_film_live_get,[d2,d3,a2,a3],24
 bra 2f
11:
 cmp 11,d0                        /* MFB+11 (电子快门音): mf_ram + 92 */
 bne 12f
 mov (mf_ram + 92),d0
 bra 2f
12:
 cmp 12,d0                        /* MFB+12 (快门音量): mf_ram + 96 */
 .ifdef OM3_AIRDROP
 bne 13f
 mov (mf_ram + 96),d0
 bra 2f
13:
 cmp 13,d0                        /* Wi-Fi button */
 bne 1f
 mov (AD_WIFI_BTN_UC),d0
 .else
 bne 1f
 mov (mf_ram + 96),d0
 .endif
 bra 2f
1:
 asl2 d0
 mov mf_ram + 12,a0
 add d0,a0
 mov (a0),d0
2:
 mov (4,sp),a1
 mov d0,(a1)
 mov (8,sp),d0
 mov d0,mdr
 add 16,sp
 clr d0
 rets

/* mf_sv <- si_sv (CALLS: d0 id, d1 mode, a1 value, a0 facade). */
mf_sv:
 add -20,sp
 mov d0,(8,sp)
 mov d1,(12,sp)
 mov a1,(16,sp)
 mov mdr,d0
 mov d0,(4,sp)
 mov (8,sp),d0
 mov (12,sp),d1
 mov (16,sp),a0
 call mf_put,[d2,d3,a2,a3],20
 mov (4,sp),d0
 mov d0,mdr
 add 20,sp
 clr d0
 rets

/* mf_put: `call mf_put,[d2,d3,a2,a3],20`: d0 id, d1 mode, a0 raw_val */
mf_put:
 mov d0,d3                        /* id */
 mov d1,d2                        /* mode */
 mov a0,a3                        /* raw_val */
 call mf_ld,[d2,d3,a2,a3],20
 mov d3,d0
 exthu d0
 add -MFB,d0
 mov d0,d3                        /* idx: 0..9 + 10=filmen */
 cmp 5,d3
 beq mf_put_fl
 cmp 10,d3
 beq mf_put_filmen
 .ifdef OM3_AIRDROP
 cmp 13,d3
 beq mf_put_adbtn
 .endif
 mov mf_max_tab,a0
 add d0,a0
 movbu (a0),d1
 mov d1,a1                        /* max_cnt in a1 */
 cmp 11,d0
 bne 30f
 mov mf_ram + 92,a2
 bra 32f
30:
 cmp 12,d0
 bne 31f
 mov mf_ram + 96,a2
 bra 32f
31:
 asl2 d0
 mov mf_ram + 12,a2
 add d0,a2
32:
 mov (a2),d0                      /* cur_val */
 cmp 0,d2
 bne 1f
 mov a3,d1
 cmp a1,d1
 bcs 7f
 clr d1
 bra 7f
1:
 cmp 2,d2
 bne 2f
 /* prev: (cur + max - 1) % max */
 mov d0,d1
 mov a1,d3
 add d3,d1
 add -1,d1
 cmp a1,d1
 bcs 7f
 sub d3,d1
 bra 7f
2:
 /* next/toggle: (cur + 1) % max */
 mov d0,d1
 inc d1
 cmp a1,d1
 bcs 7f
 clr d1
7:
 cmp d0,d1
 beq 9f
 mov d1,(a2)
 mov d0,d2                        /* save old_val */
 mov d1,d3                        /* save new_val */
 call mf_sync,[],0
 call mf_wr,[d2,d3,a2,a3],20
 cmp mf_ram + 36,a2
 bne 8f
 mov d2,d0
 mov d3,d1
 call mf_shift_apply,[d2,d3,a2,a3],20
 bra 9f
8:
9:
 ret [d2,d3,a2,a3],20

/* mf_shift_apply: d0 = old shift mode (0..2), d1 = new shift mode (0..2).
 * Auto-sets S-IS=Off (157=0) and Silent Sequential ♥L (1222=1, 3265=32) for
 * continuous electronic-shutter burst without Live View restart; restores on Off. */
mf_shift_apply:
 add -8,sp
 mov d0,(sp)
 mov d1,(4,sp)
 mov (SEC_READY),a0
 mov a0,d2
 btst 0x40,d2
 beq 9f
 mov (4,sp),d1
 cmp 0,d1
 beq .Lmf_sh_off
 /* Close Filmbox picker if currently open when entering Shift Mode */
 mov (FB_SLOT),d0
 cmp 0,d0
 beq 0f
 call fb_close,[d2,d3,a2,a3],24
0:
 /* Only snapshot user's prior S-IS (157), Drive (3265), Silent (1222) & PicMode (111) if not already saved!
  * Also guard against snapshotting Shift Mode's own ♥L (32) after a firmware upgrade. */
 mov (mf_ram + 52),d0
 cmp 1,d0
 beq 1f
 mov 3265,d0
 call ar_getv,[d2,a2],24
 cmp 32,d0
 beq 10f                           /* already in ♥L -> save clean defaults (S-IS 1, Single 0, Silent 0, Natural 2) */
 mov d0,(mf_ram + 60)
 mov 157,d0
 call ar_getv,[d2,a2],24
 mov d0,(mf_ram + 56)
 mov 1222,d0
 call ar_getv,[d2,a2],24
 mov d0,(mf_ram + 64)
 mov 111,d0
 call ar_getv,[d2,a2],24
 mov d0,(mf_ram + 68)
 bra 11f
10:
 mov 1,d0
 mov d0,(mf_ram + 56)              /* default S-IS 1 */
 clr d0
 mov d0,(mf_ram + 60)              /* default Single Shot (0) */
 mov d0,(mf_ram + 64)              /* default Silent Off (0) */
 mov 2,d0
 mov d0,(mf_ram + 68)              /* default Picture Mode Natural (2) */
11:
 mov 1,d0
 mov d0,(mf_ram + 52)
 call mf_wr,[d2,d3,a2,a3],20
1:
 /* Explicitly switch Picture Mode to Natural (2) so Shift Mode runs clean without film filters */
 mov 111,d0
 mov 2,d1
 call ar_setv,[d2,a2],20
 mov 157,d0
 clr d1
 call ar_setv,[d2,a2],20
 mov 1222,d0
 mov 1,d1
 call ar_setv,[d2,a2],20
 mov 3265,d0
 mov 32,d1                         /* V16: ♥L (32) -> per-frame shift */
 call ar_setv,[d2,a2],20
 .ifdef OM3_IS_CENTER_SHIFT
 mov 1,d0
 mov d0,(s2_drv_synced+0x40000000)
 /* Log kind=25 m=9: [9, readback_3265, readback_157, saved_drv, new_shift_mode, saved_1222] */
 mov 3265,d0
 call ar_getv,[d2,a2],24
 mov d0,d2
 mov 157,d0
 call ar_getv,[d2,a2],24
 mov s2_dng_log+0x40000000,a0
 mov 9,d1
 mov d1,(a0)
 mov d2,(4,a0)
 mov d0,(8,a0)
 mov (mf_ram + 60),d1
 mov d1,(12,a0)
 mov (4,sp),d1
 mov d1,(16,a0)
 mov (mf_ram + 64),d1
 mov d1,(20,a0)
 mov 25,d0
 mov 9,d1
 call it_tap,[d2,d3,a2,a3],24
 .endif
 bra 9f
.Lmf_sh_off:
 .ifdef OM3_IS_CENTER_SHIFT
 clr d0
 mov d0,(s2_drv_synced+0x40000000)
 .endif
 mov (mf_ram + 52),d0
 cmp 1,d0
 bne .Lmf_sh_fallback
 clr d0
 mov d0,(mf_ram + 52)
 call mf_wr,[d2,d3,a2,a3],20
 /* Restore Silent (1222) FIRST so mechanical Single (3265=0) is accepted by OM-3! */
 mov 1222,d0
 mov (mf_ram + 64),d1
 call ar_setv,[d2,a2],20
 mov 157,d0
 mov (mf_ram + 56),d1
 call ar_setv,[d2,a2],20
 mov 3265,d0
 mov (mf_ram + 60),d1
 call ar_setv,[d2,a2],20
 /* Restore prior Picture Mode (111) if not physical Creative Dial COLOR (11) */
 mov (mf_ram + 68),d1
 cmp 11,d1
 beq 9f
 mov 111,d0
 call ar_setv,[d2,a2],20
 bra 9f
.Lmf_sh_fallback:
 /* Fallback: restore Silent Off (1222=0), S-IS 1 (157=1), Single Shot (3265=0) */
 mov 1222,d0
 clr d1
 call ar_setv,[d2,a2],20
 mov 157,d0
 mov 1,d1
 call ar_setv,[d2,a2],20
 mov 3265,d0
 clr d1
 call ar_setv,[d2,a2],20
9:
 add 8,sp
 ret [d2,d3,a2,a3],20

/* MFB+5 (滤镜选择): val=0 resets all 20 films ON; val=1..20 toggles film (val-1) in flmask. */
mf_put_fl:
 cmp 0,d2
 bne 9b
 mov (mf_ram + 32),d0             /* cur flmask */
 mov a3,d1                        /* picked item 0..20 */
 cmp 0,d1
 bne 1f
 mov 0x000fffff,d1                /* 0 = 全部开 */
 bra 2f
1:
 cmp 21,d1
 bcc 9b
 add -1,d1                        /* film idx 0..19 */
 mov 1,d2
 asl d1,d2                        /* bit = 1 << j */
 mov d0,d1
 xor d2,d1                        /* toggle bit j */
 and 0x000fffff,d1
 cmp 0,d1
 beq 9b                           /* never disable the last remaining film */
2:
 cmp d0,d1
 beq 9b
 mov d1,(mf_ram + 32)
 call mf_sync,[],0
 call mf_wr,[d2,d3,a2,a3],20
 ret [d2,d3,a2,a3],20

/* MFB+10 (胶卷滤镜): d2 = mode (0=set raw a3, 1=next, 2=prev). Bidirectional sync with Film Box & Picture Mode. */
 .ifdef OM3_AIRDROP

mf_put_adbtn:
 cmp 0,d2
 bne 8f
 mov a3,d0
 cmp 2,d0
 bcc 9f
 bra 7f
8:
 mov (AD_WIFI_BTN_UC),d0
 xor 1,d0
7:
 mov (AD_WIFI_BTN_UC),d1
 cmp d1,d0
 beq 9f
 mov d0,(AD_WIFI_BTN_UC)
 mov 1,d0
 mov d0,(AD_BTN_DIRT_UC)
9:
 ret [d2,d3,a2,a3],20


 .endif
mf_put_filmen:
 call mf_film_live_get,[d2,d3,a2,a3],24
 cmp 0,d2
 bne 1f
 mov a3,d1
 cmp 2,d1
 bcs 2f
 clr d1
 bra 2f
1:
 mov d0,d1
 xor 1,d1
2:
 cmp 0,d1
 beq 3f
 clr d0                           /* 0 = use remembered last_slot */
 call mf_film_set_on,[d2,d3,a2,a3],28
 ret [d2,d3,a2,a3],20
3:
 call mf_film_set_off,[d2,d3,a2,a3],28
 ret [d2,d3,a2,a3],20

/* mf_film_live_get: `call mf_film_live_get,[d2,d3,a2,a3],24` -> d0 = 1 if Film Filter active, 0 otherwise.
 * Also snapshots non-COLOR stock Picture Mode (897/111) and keeps FB_OFF / MF_CFG_FILMEN synced. */
mf_film_live_get:
 mov 897,d0
 call fb_setting,[],4
 mov d0,d2                        /* cur_897 */
 mov 111,d0
 call fb_setting,[],4
 mov d0,d3                        /* cur_111 */
 cmp 901,d2
 beq 1f
 /* Non-COLOR family (Standard 898 / ART 899 / CRT 900 / MONO 988): snapshot stock mode & report OFF */
 cmp 898,d2
 beq 10f
 cmp 899,d2
 beq 10f
 cmp 900,d2
 beq 10f
 cmp 988,d2
 bne 8f
10:
 cmp 11,d3
 beq 8f
 mov d2,(mf_ram + 76)
 mov d3,(mf_ram + 80)
 bra 8f
1:
 mov d3,d0
 call fl_k,[],0
 cmp 0,d0
 blt 8f
 mov d0,d2                        /* k = 0..3 */
 PVAL 7f
 mov a2,a0
 add d2,a0
 movbu (LIDX,a0),d1
 extb d1
 cmp 1,d1
 blt 8f
 cmp 5,d1
 bgt 8f
 /* Active film on COLOR k, look n (1..5): slot = 5*k + n */
 mov d2,d0
 asl2 d0
 add d2,d0
 add d1,d0
 mov d0,(mf_ram + 84)
 mov d0,(FB_LAST)
 mov (FB_OFF),d0
 cmp 0,d0
 bne 8f
 mov 1,d0
 mov d0,(mf_ram + 72)
 mov d0,(MF_CFG_FILMEN)
 ret [d2,d3,a2,a3],24
7:
 /* P not loaded yet: return persisted MF_CFG_FILMEN */
 mov (MF_CFG_FILMEN),d0
 ret [d2,d3,a2,a3],24
8:
 mov 32,d0
 mov d0,(FB_OFF)
 clr d0
 mov d0,(mf_ram + 72)
 mov d0,(MF_CFG_FILMEN)
 ret [d2,d3,a2,a3],24

/* mf_film_set_on: `call mf_film_set_on,[d2,d3,a2,a3],28`, d0 = explicit_slot (1..20) or 0 (use saved).
 * Snapshots non-COLOR stock mode, exits Shift Mode if active, activates 897=901 & 901=FV0-1+slot, persists OM3M. */
mf_film_set_on:
 mov d0,(4,sp)
 call mf_ld,[d2,d3,a2,a3],20
 mov 1,d0
 movbu d0,(mf_film_busy)
 /* 1) Snapshot current non-COLOR stock mode before switching to COLOR (901) */
 mov 897,d0
 call fb_setting,[],4
 mov d0,d2
 cmp 901,d2
 beq 1f
 cmp 898,d2
 beq 10f
 cmp 899,d2
 beq 10f
 cmp 900,d2
 beq 10f
 cmp 988,d2
 bne 1f
10:
 mov 111,d0
 call fb_setting,[],4
 cmp 11,d0
 beq 1f
 mov d2,(mf_ram + 76)
 mov d0,(mf_ram + 80)
1:
 /* 2) Mutual exclusion: exit Shift Mode cleanly if currently active */
 .ifdef OM3_IS_CENTER_SHIFT
 mov (MF_CFG_SHIFT),d0
 cmp 0,d0
 beq 2f
 clr d1
 mov d1,(MF_CFG_SHIFT)
 mov d1,(mf_ram + 36)
 call mf_shift_apply,[d2,d3,a2,a3],20
2:
 .endif
 /* 3) Resolve target film slot (1..20): explicit -> mf_ram+84 -> FB_LAST -> 1; verify enabled in FLMASK */
 mov (4,sp),d2
 cmp 1,d2
 bcs 30f
 cmp 21,d2
 bcs 32f
30:
 mov (mf_ram + 84),d2
 cmp 1,d2
 bcs 31f
 cmp 21,d2
 bcs 32f
31:
 mov (FB_LAST),d2
 cmp 1,d2
 bcs 310f
 cmp 21,d2
 bcs 32f
310:
 mov 1,d2
32:
 /* Verify target slot is enabled in FLMASK AND present in LOOKS.BIN (fl_has);
  * if not, scan 1..20 for the first enabled, non-empty film roll. */
 PVAL 35f
 mov (LPTR,a2),a3
 cmp 0,a3
 beq 35f
 mov d2,d0
 add -1,d0
 mov a3,a0
 call fl_has,[],0
 cmp 0,d0
 bne 35f
 clr d2
33:
 mov d2,d0
 mov a3,a0
 call fl_has,[],0
 cmp 0,d0
 bne 34f
 inc d2
 cmp 20,d2
 bcs 33b
 clr d2
34:
 inc d2
35:
 mov d2,(4,sp)
 /* 4) Update runtime mirrors + persist OM3M */
 clr d0
 mov d0,(FB_OFF)
 mov d2,(FB_LAST)
 mov d2,(mf_ram + 84)
 mov 1,d0
 mov d0,(mf_ram + 72)
 mov d0,(MF_CFG_FILMEN)
 call mf_wr,[d2,d3,a2,a3],20
 /* 5) Apply 897=901 (bypassing dm_turn) and 901=FV0-1+slot if settings facade is ready */
 mov (SEC_READY),d0
 btst 0x40,d0
 beq 9f
 mov 897,d0
 call fb_setting,[],4
 cmp 901,d0
 beq 4f
 call fw_snapshot,[d2,d3,a2,a3],20
 mov 1,d0
 mov d0,(fw_enter)                /* 897 can expose the old COLOR before our 901 write */
 mov (rc_in),a0
 cmp 0,a0
 beq 40f
 mov 0,a1
 mov 897,d0
 mov 901,d1
 call manager,[d2,d3,a2,a3],68
 bra 4f
40:
 mov 897,d0
 mov 901,d1
 call ar_setv,[d2,a2],20
4:
 mov (4,sp),d1
 add FV0 - 1,d1
 mov (rc_in),a0
 cmp 0,a0
 beq 41f
 mov 0,a1
 mov 901,d0
 call sx_set,[d2,d3,a2,a3],68
 bra 9f
41:
 mov 901,d0
 call ar_setv,[d2,a2],20
 bra 91f
9:
 mov (SEC_READY),d0
 btst 0x40,d0
 beq 92f
91:
 clr d0
 mov d0,(fw_enter)
92:
 clr d0
 movbu d0,(mf_film_busy)
 mov (4,sp),d0
 ret [d2,d3,a2,a3],28

/* mf_film_set_off: `call mf_film_set_off,[d2,d3,a2,a3],28`.
 * Remembers active film slot, sets FB_OFF=32 & MF_CFG_FILMEN=0, disables physical film,
 * persists OM3M, and restores prior non-COLOR stock Picture Mode (default 898 + Natural 2). */
mf_film_set_off:
 call mf_ld,[d2,d3,a2,a3],20
 mov 1,d0
 movbu d0,(mf_film_busy)
 mov (SEC_READY),d0
 btst 0x40,d0
 beq 8f
 PVAL 8f
 mov 4,d0                         /* no destination COLOR: save the departing film */
 clr d1
 clr d2
 call fw_keep,[d2,d3,a2,a3],48
 mov (rc_in),a0
 mov 0,a1
 call fw_restore,[d2,d3,a2,a3],28
8:
 /* 1) If not called from Film Box browse, remember current active film slot before leaving COLOR */
 mov (FB_SLOT),d0
 cmp 0,d0
 bne 1f
 mov 897,d0
 call fb_setting,[],4
 cmp 901,d0
 bne 1f
 mov 111,d0
 call fb_setting,[],4
 call fl_k,[],0
 cmp 0,d0
 blt 1f
 mov d0,d2
 PVAL 1f
 mov a2,a0
 add d2,a0
 movbu (LIDX,a0),d1
 extb d1
 cmp 1,d1
 blt 1f
 cmp 5,d1
 bgt 1f
 mov d2,d0
 asl2 d0
 add d2,d0
 add d1,d0
 mov d0,(mf_ram + 84)
 mov d0,(FB_LAST)
1:
 /* 2) Update runtime mirrors, disable physical film, persist OM3M */
 mov 32,d0
 mov d0,(FB_OFF)
 clr d0
 mov d0,(mf_ram + 72)
 mov d0,(MF_CFG_FILMEN)
 mov -1,d0
 mov d0,(ph_cur_slot)
 call mf_wr,[d2,d3,a2,a3],20
 /* 3) If camera is currently in COLOR (897==901), restore remembered non-COLOR stock Picture Mode */
 mov (SEC_READY),d0
 btst 0x40,d0
 beq 9f
 mov 897,d0
 call fb_setting,[],4
 cmp 901,d0
 bne 9f                           /* already in non-COLOR stock mode: keep user's choice untouched! */
 mov (mf_ram + 76),d2             /* saved_fam */
 mov (mf_ram + 80),d3             /* saved_pm */
 cmp 898,d2
 beq 2f
 cmp 899,d2
 beq 20f
 cmp 900,d2
 beq 20f
 cmp 988,d2
 beq 20f
 mov 898,d2
 mov 2,d3
 bra 21f
2:
 /* Standard family (898): ensure pm is a valid standard Picture Mode (default Natural=2) */
 cmp 21,d3
 bcc 22f
 cmp 11,d3
 beq 22f
 mov d3,d0
 call fl_k,[],0
 cmp 0,d0
 blt 21f
22:
 mov 2,d3                         /* Natural */
 bra 21f
20:
 /* ART/CRT/MONO: ensure non-zero or fall back to Standard Natural */
 cmp 0,d3
 bne 21f
 mov 898,d2
 mov 2,d3
21:
 mov d2,(4,sp)                    /* target fam */
 mov d3,(8,sp)                    /* target pm */
 mov (rc_in),a0
 cmp 0,a0
 beq 30f
 mov 0,a1
 mov 897,d0
 mov d2,d1
 call manager,[d2,d3,a2,a3],68    /* set 897 = saved_fam directly (bypassing dm_turn) */
 bra 31f
30:
 mov 897,d0
 mov d2,d1
 call ar_setv,[d2,a2],20
31:
 mov (4,sp),d0                    /* target sub-setting (898/899/900/988) */
 mov (8,sp),d1                    /* target pm */
 call ar_setv,[d2,a2],20
 mov 111,d0
 call fb_setting,[],4
 mov (8,sp),d1
 cmp d1,d0
 beq 9f
 mov 111,d0
 call ar_setv,[d2,a2],20
9:
 clr d0
 movbu d0,(mf_film_busy)
 ret [d2,d3,a2,a3],28

/* mf_on_flset: `call mf_on_flset,[d2,d3,a2,a3],24`, d0 = k (0..3), d1 = n (0=plain COLOR, 1..5=film).
 * Called from fl_set (editor.s) so direct stock Picture Mode picks sync FB_OFF / MF_CFG_FILMEN / OM3M. */
mf_on_flset:
 cmp 0,d1
 beq 2f
 mov d0,d2
 asl2 d2
 add d0,d2
 add d1,d2                        /* slot = 5*k + n (1..20) */
 clr d0
 mov d0,(FB_OFF)
 mov d2,(FB_LAST)
 mov 1,d0
 mov d0,(MF_CFG_FILMEN)
 movbu (mf_ok),d0
 cmp 0,d0
 beq 9f
 movbu (mf_film_busy),d0
 cmp 0,d0
 bne 9f
 mov (mf_ram + 72),d0
 cmp 1,d0
 bne 1f
 mov (mf_ram + 84),d0
 cmp d2,d0
 beq 9f
1:
 mov 1,d0
 mov d0,(mf_ram + 72)
 mov d2,(mf_ram + 84)
 call mf_wr,[d2,d3,a2,a3],20
 ret [d2,d3,a2,a3],24
2:
 mov 32,d0
 mov d0,(FB_OFF)
 clr d0
 mov d0,(MF_CFG_FILMEN)
 movbu (mf_ok),d0
 cmp 0,d0
 beq 9f
 movbu (mf_film_busy),d0
 cmp 0,d0
 bne 9f
 mov (mf_ram + 72),d0
 cmp 0,d0
 beq 9f
 clr d0
 mov d0,(mf_ram + 72)
 call mf_wr,[d2,d3,a2,a3],20
9:
 ret [d2,d3,a2,a3],24

/* mf_cnt / mf_vbi / mf_sel / mf_def: CALLS facade handlers. */
mf_cnt:
 exthu d0
 add -MFB,d0
 mov mf_max_tab,a0
 add d0,a0
 movbu (a0),d0
 rets

mf_vbi:
 exthu d0
 add -MFB,d0
 mov mf_max_tab,a0
 add d0,a0
 movbu (a0),d0                    /* max_cnt */
 mov d0,a0
 mov d1,d0
 cmp a0,d0
 bcs 2f
 clr d0
2:
 rets

mf_sel:
 exthu d0
 add -MFB,d0
 mov mf_max_tab,a0
 add d0,a0
 movbu (a0),d0
 mov d0,a0
 clr d0
 cmp a0,d1
 bcc 2f
 mov 1,d0
2:
 rets

mf_def:
 cmp 0,a1
 beq 1f
 exthu d0
 add -MFB,d0
 mov mf_def_tab,a0
 add d0,a0
 movbu (a0),d1
 mov d1,(a1)
 clr d0
 rets
1:
 mov -268435434,d0
 rets

/* mf_str_get: `call mf_str_get,[d2,d3,a2,a3],20` from st_get: d0 = ST_MF_SPLIT .. ST_MF_END-1 -> a0 = UTF-16LE ptr. */
mf_str_get:
 cmp ST_MF_S_END,d0
 bcc 1f
 mov d0,d2
 add -ST_MF_SPLIT,d2
 asl2 d2
 mov mf_strs,a0
 add d2,a0
 mov (a0),a0
 ret [d2,d3,a2,a3],20
1:
 cmp ST_MF_FLCNT,d0
 bne mf_str_fl
 /* Dynamic "NN/20" count of enabled bits in MF_CFG_FLMASK. */
 mov (MF_CFG_FLMASK),d0
 and 0x000fffff,d0
 clr d1                           /* popcount */
 mov 20,d2
2:
 btst 1,d0
 beq 3f
 inc d1
3:
 lsr 1,d0
 add -1,d2
 bne 2b
 mov mf_flcnt_buf,a0
 mov a0,a1
 cmp 10,d1
 bcs 4f
 /* tens digit '1' or '2' */
 mov '1',d2
 cmp 20,d1
 bcs 5f
 mov '2',d2
 add -20,d1
 bra 6f
5:
 add -10,d1
6:
 movhu d2,(a1)
 add 2,a1
4:
 add '0',d1
 movhu d1,(a1)
 add 2,a1
 mov '/',d2
 movhu d2,(a1)
 add 2,a1
 mov '2',d2
 movhu d2,(a1)
 add 2,a1
 mov '0',d2
 movhu d2,(a1)
 add 2,a1
 clr d2
 movhu d2,(a1)
 ret [d2,d3,a2,a3],20

/* Dynamic "[开] 1:Name" or "[关] 1:Name" into mf_flstr_buf + j * 48 (j = 0..19). */
mf_str_fl:
 add -ST_MF_FL0,d0                /* j = 0..19 */
 mov d0,d2                        /* save j */
 mov 48,d1
 mulu d1,d0
 mov mf_flstr_buf,a0
 add d0,a0
 mov a0,a1                        /* write cursor */

 /* Prefix: 开 (0x5f00) or 关 (0x5173) + ' ' */
 mov (MF_CFG_FLMASK),d0
 lsr d2,d0
 btst 1,d0
 beq 1f
 mov 0x5f00,d1                    /* 开 */
 bra 2f
1:
 mov 0x5173,d1                    /* 关 */
2:
 movhu d1,(a1)
 add 2,a1
 mov ' ',d1
 movhu d1,(a1)
 add 2,a1

 /* Film number 1..20 + ':' */
 mov d2,d1
 inc d1
 cmp 10,d1
 bcs 3f
 mov '1',d3
 cmp 20,d1
 bcs 4f
 mov '2',d3
 add -20,d1
 bra 5f
4:
 add -10,d1
5:
 movhu d3,(a1)
 add 2,a1
3:
 add '0',d1
 movhu d1,(a1)
 add 2,a1
 mov ':',d1
 movhu d1,(a1)
 add 2,a1

 /* Append up to 16 ASCII bytes from LOOKS.BIN name table (LPTR + 1312 + 16*j) if loaded. */
 movhu (STATE),d0
 add -1,d0
 cmp HMAX,d0
 bcc mf_fl_noname
 btst 3,d0
 bne mf_fl_noname
 mov d0,a2
 add POOL,a2
 mov (a2),d0
 cmp MAGIC,d0
 bne mf_fl_noname
 mov (LPTR,a2),a2
 cmp 0,a2
 beq mf_fl_noname
 mov d2,d0
 asl 4,d0                         /* 16 * j */
 add 1312,d0
 add d0,a2
 movbu (a2),d0
 cmp 0,d0
 beq mf_fl_noname
 mov 16,d3
6:
 movbu (a2),d0
 cmp 0,d0
 beq mf_fl_done
 movhu d0,(a1)
 inc a2
 add 2,a1
 add -1,d3
 bne 6b
 bra mf_fl_done

mf_fl_noname:
 mov 'F',d0
 movhu d0,(a1)
 add 2,a1
 mov 'I',d0
 movhu d0,(a1)
 add 2,a1
 mov 'L',d0
 movhu d0,(a1)
 add 2,a1
 mov 'M',d0
 movhu d0,(a1)
 add 2,a1

mf_fl_done:
 clr d0
 movhu d0,(a1)
 ret [d2,d3,a2,a3],20

 .ifdef OM3_AIRDROP
mf_max_tab: .byte 2, 11, 6, 3, 2, 21, 3, 2, 2, 4, 2, 4, 6, 2
mf_def_tab: .byte 1, 5, 0, 2, 1, 0, 0, 0, 0, 0, 1, 0, 3, 0
 .else
mf_max_tab: .byte 2, 11, 6, 3, 2, 21, 3, 2, 2, 4, 2, 4, 6
mf_def_tab: .byte 1, 5, 0, 2, 1, 0, 0, 0, 0, 0, 1, 0, 3
 .endif

/* ---- UTF-16LE strings for st_get (0x7f70 .. 0x7f97) ---- */
 .balign 4
mf_strs:
 .long mf_s_split, mf_s_ofs
 .long mf_s_m5, mf_s_m4, mf_s_m3, mf_s_m2, mf_s_m1
 .long mf_s_0, mf_s_p1, mf_s_p2, mf_s_p3, mf_s_p4, mf_s_p5
 .long mf_s_card, mf_s_pos
 .long mf_s_c1, mf_s_c2, mf_s_c3, mf_s_c4, mf_s_c5
 .long mf_s_pl, mf_s_pc, mf_s_pr
 .long mf_s_prev, mf_s_fl, mf_s_flall
 .long mf_s_shift, mf_s_sx3, mf_s_sx4
 .long mf_s_wind
 .long mf_s_theme, mf_s_th0, mf_s_th1, mf_s_th0 /* retain reserved string id 0x7f91 */
 .long mf_s_hud, mf_s_hud0, mf_s_hud1, mf_s_hud2, mf_s_hud3
 .long mf_s_filmen
 .long mf_s_esnd, mf_s_es1, mf_s_es2, mf_s_es3
 .long mf_s_evol, mf_s_ev1, mf_s_ev2, mf_s_ev3, mf_s_ev4, mf_s_ev5, mf_s_ev6
 .ifdef OM3_AIRDROP
 .long mf_s_adbtn, mf_s_adb0, mf_s_adb1
 .endif

 .balign 2
mf_s_split: .hword 0x5206, 0x50cf, 0x5bf9, 0x7126, 0                /* 分像对焦 */
mf_s_ofs:   .hword 0x5408, 0x7126, 0x5fae, 0x8c03, 0                /* 合焦微调 */
mf_s_m5:    .hword '-', '5', 0
mf_s_m4:    .hword '-', '4', 0
mf_s_m3:    .hword '-', '3', 0
mf_s_m2:    .hword '-', '2', 0
mf_s_m1:    .hword '-', '1', 0
mf_s_0:     .hword '0', 0
mf_s_p1:    .hword '+', '1', 0
mf_s_p2:    .hword '+', '2', 0
mf_s_p3:    .hword '+', '3', 0
mf_s_p4:    .hword '+', '4', 0
mf_s_p5:    .hword '+', '5', 0
mf_s_card:  .hword 0x56fe, 0x5361, 0                                /* 图卡 */
mf_s_pos:   .hword 0x56fe, 0x5361, 0x4f4d, 0x7f6e, 0                /* 图卡位置 */
mf_s_c1:    .hword 0x5361, '1', 0                                   /* 卡1 */
mf_s_c2:    .hword 0x5361, '2', 0                                   /* 卡2 */
mf_s_c3:    .hword 0x5361, '3', 0                                   /* 卡3 */
mf_s_c4:    .hword 0x5361, '4', 0                                   /* 卡4 */
mf_s_c5:    .hword 0x5361, '5', 0                                   /* 卡5 */
mf_s_pl:    .hword 0x5de6, 0x4e0b, 0                                /* 左下 */
mf_s_pc:    .hword 0x5c45, 0x4e2d, 0                                /* 居中 */
mf_s_pr:    .hword 0x53f3, 0x4e0b, 0                                /* 右下 */
mf_s_prev:  .hword 0x56fe, 0x5361, 0x9884, 0x89c8, 0                /* 图卡预览 */
mf_s_fl:    .hword 0x6ee4, 0x955c, 0x9009, 0x62e9, 0                /* 滤镜选择 */
mf_s_flall: .hword 0x5168, 0x90e8, 0x5f00, 0                        /* 全部开 */
mf_s_shift: .hword 0x4f4d, 0x79fb, 0x6269, 0x5e45, 0                /* 位移扩幅 */
mf_s_sx3:   .hword '3', 0x5f20, 'X', 'P', 'a', 'n', 0               /* 3张XPan */
mf_s_sx4:   .hword '4', 0x5f20, 'A', 'P', 'S', '-', 'C', 0          /* 4张APS-C */
mf_s_wind:  .hword 0x624b, 0x52a8, 0x8fc7, 0x7247, 0                /* 手动过片 */
mf_s_theme: .hword 0x663e, 0x793a, 0x98ce, 0x683c, 0                /* 显示风格 */
mf_s_th0:   .hword 0x6807, 0x51c6, 0x914d, 0x8272, 0                /* 标准配色 */
mf_s_th1:   .hword 0x7ecf, 0x5178, 0x9ed1, 0x7ea2, 0                /* 经典黑红 */
mf_s_hud:   .hword 0x53d6, 0x666f, 0x663e, 0x793a, 0                /* 取景显示 */
mf_s_hud0:  .hword 0x6807, 0x51c6, 0                                /* 标准 */
mf_s_hud1:  .hword 0x66dd, 0x5149, '+', 0x5f20, 0x6570, 0           /* 曝光+张数 */
mf_s_hud2:  .hword 0x4ec5, 0x66dd, 0x5149, 0                        /* 仅曝光 */
mf_s_hud3:  .hword 0x5149, 0x5b66, 0x4eae, 0x7ebf, 0                /* 光学亮线 */
mf_s_filmen:.hword 0x80f6, 0x7247, 0x6ee4, 0x955c, 0                /* 胶片滤镜 */
mf_s_esnd:  .hword 0x7535, 0x5b50, 0x5feb, 0x95e8, 0x97f3, 0        /* 电子快门音 */
mf_s_es1:   .hword 0x97f3, 0x6548, '1', 0                           /* 音效1 */
mf_s_es2:   .hword 0x97f3, 0x6548, '2', 0                           /* 音效2 */
mf_s_es3:   .hword 0x97f3, 0x6548, '3', 0                           /* 音效3 */
mf_s_evol:  .hword 0x5feb, 0x95e8, 0x97f3, 0x91cf, 0                /* 快门音量 */
mf_s_ev1:   .hword '1', 0
mf_s_ev2:   .hword '2', 0
mf_s_ev3:   .hword '3', 0
mf_s_ev4:   .hword '4', 0
mf_s_ev5:   .hword '5', 0
mf_s_ev6:   .hword '6', 0
 .ifdef OM3_AIRDROP
mf_s_adbtn: .hword 'W','i','-','F','i',' ',0x6309,0x94ae,0 /* Wi-Fi 按钮 */
mf_s_adb0:  .hword 'A','i','r','D','r','o','p',0 /* AirDrop */
mf_s_adb1:  .hword 0x539f,0x7248,'W','i','-','F','i',0 /* 原版Wi-Fi */
 .endif

/* Dynamic UTF-16LE string buffers (16 B for "NN/20", 20 x 48 B = 960 B for film toggle rows). */
 .balign 4
mf_flcnt_buf: .space 16, 0
mf_flstr_buf: .space 20 * 48, 0

/* ---- Runtime state & cache-line-isolated uncached mirrors ---- */
 .balign 4
mf_ram:
 .space MF_LEN, 0
mf_ok:
 .byte 0
mf_pend:
 .byte 0
mf_sh_saved:
 .byte 0
mf_film_busy:
 .byte 0
ui_bt_masked:
 .byte 0
ui_bt_b41:
 .byte 0
ui_bt_b43:
 .byte 0
 .balign 4
ui_ds0_buf:
 .space 92, 0
mf_sh_is:
 .long 0
mf_sh_drv:
 .long 0
 .balign 64                       /* isolate uncached MF_CFG_* from cached mf_ram/mf_pend! */
mf_cfg_split:  .long 1
mf_cfg_ofs:    .long 5
mf_cfg_card:   .long 0
mf_cfg_pos:    .long 2
mf_cfg_prev:   .long 1
mf_cfg_flmask: .long 0x000fffff
mf_cfg_shift:  .long 0
mf_cfg_wind:   .long 0
mf_cfg_theme:  .long 0
mf_cfg_hud:    .long 0
mf_cfg_filmen: .long 1
ui_pal_cur:    .long 0
mf_cfg_date:   .long 0
mf_cfg_esnd:   .long 0
mf_cfg_evol:   .long 3
 .balign 64
 .set MF_CFG_SPLIT,  mf_cfg_split  + 0x40000000
 .set MF_CFG_OFS,    mf_cfg_ofs    + 0x40000000
 .set MF_CFG_CARD,   mf_cfg_card   + 0x40000000
 .set MF_CFG_POS,    mf_cfg_pos    + 0x40000000
 .set MF_CFG_PREV,   mf_cfg_prev   + 0x40000000
 .set MF_CFG_FLMASK, mf_cfg_flmask + 0x40000000
 .set MF_CFG_SHIFT,  mf_cfg_shift  + 0x40000000
 .set MF_CFG_WIND,   mf_cfg_wind   + 0x40000000
 .set MF_CFG_THEME,  mf_cfg_theme  + 0x40000000
 .set MF_CFG_HUD,    mf_cfg_hud    + 0x40000000
 .set MF_CFG_FILMEN, mf_cfg_filmen + 0x40000000
 .set MF_CFG_DATE,   mf_cfg_date   + 0x40000000
 .set MF_CFG_ESND,   mf_cfg_esnd   + 0x40000000
 .set MF_CFG_EVOL,   mf_cfg_evol   + 0x40000000
 .set UI_PAL_CUR,    ui_pal_cur    + 0x40000000

/* ---- Minimalist Viewfinder / Live View HUD (Rear LCD + EVF) ----
 * si_min_apply: `call si_min_apply,[d2,d3,a2,a3],24`, a0 = si_upd's sp.
 *   MF_CFG_HUD == 0: 关 (stock Info 1/2/3; restores top-left BT/Wi-Fi pill if previously masked)
 *   MF_CFG_HUD == 1: 曝光+张数 (keeps Shutter, Aperture, ISO, EV numeric value, Still frame count)
 *   MF_CFG_HUD == 2: 仅曝光   (keeps only Shutter, Aperture, ISO) */
si_min_apply:
 /* The custom UI (MF_CFG_THEME == 1) renders their own private OSD1 canvas with MF_CFG_HUD density;
  * Standard Stock Mode (MF_CFG_THEME == 0) MUST remain 100% pure untouched stock OM-3 UI!
  * Never zero stock Genifa Live View widget flags or hide the BT/Wi-Fi pill; only restore if previously masked. */
 bra .Lsi_min_restore

.Lsi_min_restore:
 movbu (ui_bt_masked),d0
 cmp 0,d0
 beq .Lsi_min_done
 clr d0
 movbu d0,(ui_bt_masked)
 mov ui_ds0_buf,a0
 clr d0
 mov 90,d1
 call ds_get,[],4
 cmp 0,d0
 beq .Lsi_min_done
 movbu (ui_ds0_buf + 41),d0
 cmp 0,d0
 bne 5f
 movbu (ui_bt_b41),d0
 movbu d0,(ui_ds0_buf + 41)
5:
 movbu (ui_ds0_buf + 43),d0
 cmp 0,d0
 bne 6f
 movbu (ui_bt_b43),d0
 movbu d0,(ui_ds0_buf + 43)
6:
 mov ui_ds0_buf,a0
 clr d0
 mov 90,d1
 mov 0,a1
 call ds_put,[d2,a2],16

.Lsi_min_done:
 ret [d2,d3,a2,a3],24

 .include "si_min_tab.inc"

/* ---- Patched menu tables populated by firmware/build.py ---- */
 .balign 4
mf_recs:                          /* 5 x 36 B = 180 B (MF Assist: stock 283, 566, 1892 + split, ofs) */
 .space 36 * 5, 0
mf_recs_end:
 .balign 4
mf_ord:                           /* 5 x u16 = 10 B (row order for mode 0x11a) */
 .space 2 * 5, 0
mf_ord_end:
 .balign 4
mf_ofs_vals:                      /* 11 x 12 B = 132 B (list-row value list for -5..+5) */
 .space 12 * 11, 0
mf_ofs_vals_end:
 .balign 4
/* 1) Cam1 -> 2. Picture Mode/WB (0xcc: 7 stock + 2 ours = 9 rows; vals 5+2=7; acts 5+2=7): */
pm_ord:                           /* 9 x u16 = 18 B */
 .space 2 * 9, 0
pm_ord_end:
 .balign 4
pm_labels:                        /* 9 x 12 B = 108 B */
 .space 12 * 9, 0
pm_labels_end:
 .balign 4
pm_helps:                         /* 9 x 12 B = 108 B */
 .space 12 * 9, 0
pm_helps_end:
 .balign 4
pm_vals:                          /* 7 x 8 B = 56 B */
 .space 8 * 7, 0
pm_vals_end:
 .balign 4
pm_acts:                          /* 7 x 24 B = 168 B */
 .space 24 * 7, 0
pm_acts_end:
 .balign 4
/* 2) Cam1 -> 7. Drive Mode (0xd1: 6 stock + 3 ours = 9 rows; vals 3+3=6; acts 6+3=9): */
drv_ord:                          /* 9 x u16 = 18 B */
 .space 2 * 9, 0
drv_ord_end:
 .balign 4
drv_labels:                       /* 9 x 12 B = 108 B */
 .space 12 * 9, 0
drv_labels_end:
 .balign 4
drv_helps:                        /* 9 x 12 B = 108 B */
 .space 12 * 9, 0
drv_helps_end:
 .balign 4
drv_vals:                         /* 6 x 8 B = 48 B */
 .space 8 * 6, 0
drv_vals_end:
 .balign 4
drv_acts:                         /* 9 x 24 B = 216 B */
 .space 24 * 9, 0
drv_acts_end:
 .balign 4
/* 3) Cam2 -> 1. Computational Modes (0xd3: 6 stock + 1 ours = 7 rows; vals 6+1=7; acts 6+1=7): */
cp_ord:                           /* 7 x u16 = 14 B */
 .space 2 * 7, 0
cp_ord_end:
 .balign 4
cp_labels:                        /* 7 x 12 B = 84 B */
 .space 12 * 7, 0
cp_labels_end:
 .balign 4
cp_helps:                         /* 7 x 12 B = 84 B */
 .space 12 * 7, 0
cp_helps_end:
 .balign 4
cp_vals:                          /* 7 x 8 B = 56 B */
 .space 8 * 7, 0
cp_vals_end:
 .balign 4
cp_acts:                          /* 7 x 24 B = 168 B */
 .space 24 * 7, 0
cp_acts_end:
 .balign 4
/* 4) Cam2 -> 2. Other Shooting Functions (0xd4: 5 stock + 3 ours = 8 rows; vals 4+3=7; acts 3+3=6): */
ot_ord:                           /* 8 x u16 = 16 B */
 .space 2 * 8, 0
ot_ord_end:
 .balign 4
ot_labels:                        /* 8 x 12 B = 96 B */
 .space 12 * 8, 0
ot_labels_end:
 .balign 4
ot_helps:                         /* 8 x 12 B = 96 B */
 .space 12 * 8, 0
ot_helps_end:
 .balign 4
ot_vals:                          /* 7 x 8 B = 56 B */
 .space 8 * 7, 0
ot_vals_end:
 .balign 4
ot_acts:                          /* 6 x 24 B = 144 B */
 .space 24 * 6, 0
ot_acts_end:
 .balign 4
/* 5) Gear -> 4. Information / EVF Style (0xe9: 6 stock + 2 ours = 8 rows; vals 3+2=5; acts 5+2=7): */
inf_ord:                          /* 8 x u16 = 16 B */
 .space 2 * 8, 0
inf_ord_end:
 .balign 4
inf_labels:                       /* 8 x 12 B = 96 B */
 .space 12 * 8, 0
inf_labels_end:
 .balign 4
inf_helps:                        /* 8 x 12 B = 96 B */
 .space 12 * 8, 0
inf_helps_end:
 .balign 4
inf_vals:                         /* 5 x 8 B = 40 B */
 .space 8 * 5, 0
inf_vals_end:
 .balign 4
inf_acts:                         /* 7 x 24 B = 168 B */
 .space 24 * 7, 0
inf_acts_end:
 .balign 4
/* Inline value-display lists shared across top-level tab rows (obj_ptr = TAB_ROW_OBJ): */
cp_card_vals:                     /* 6 x 12 B = 72 B */
 .space 12 * 6, 0
cp_card_vals_end:
 .balign 4
cp_pos_vals:                      /* 3 x 12 B = 36 B */
 .space 12 * 3, 0
cp_pos_vals_end:
 .balign 4
cp_prev_vals:                     /* 2 x 12 B = 24 B */
 .space 12 * 2, 0
cp_prev_vals_end:
 .balign 4
cp_fl_vals:                       /* 1 x 12 B = 12 B (val 0 -> ST_MF_FLCNT "NN/20") */
 .space 12 * 1, 0
cp_fl_vals_end:
 .balign 4
cp_shift_vals:                    /* 3 x 12 B = 36 B (0=关, 1=3张XPan, 2=4张APS-C) */
 .space 12 * 3, 0
cp_shift_vals_end:
 .balign 4
cp_theme_vals:                    /* 2 x 12 B = 24 B (0=标准配色, 1=经典黑红) */
 .space 12 * 2, 0
cp_theme_vals_end:
 .balign 4
cp_hud_vals:                      /* 4 x 12 B = 48 B (0=标准, 1=曝光+张数, 2=仅曝光, 3=光学亮线) */
 .space 12 * 4, 0
cp_hud_vals_end:
 .balign 4
cp_esnd_vals:                     /* 4 x 12 B = 48 B (0=关, 1=音效1, 2=音效2, 3=音效3) */
 .space 12 * 4, 0
cp_esnd_vals_end:
 .balign 4
cp_evol_vals:                     /* 6 x 12 B = 72 B (0..5 -> 1..6) */
 .space 12 * 6, 0
cp_evol_vals_end:
 .balign 4
/* Picker screens (0x42, keys 0x63..0x6c): */
mf_ptitles:                       /* 10 x 8 B = 80 B */
 .space 8 * MF_N, 0
mf_ptitles_end:
 .balign 4
mf_pofs_vals:                     /* 11 x 12 B = 132 B */
 .space 12 * 11, 0
mf_pofs_vals_end:
 .balign 4
mf_pcard_vals:                    /* 6 x 12 B = 72 B */
 .space 12 * 6, 0
mf_pcard_vals_end:
 .balign 4
mf_ppos_vals:                     /* 3 x 12 B = 36 B */
 .space 12 * 3, 0
mf_ppos_vals_end:
 .balign 4
mf_pfl_vals:                      /* 21 x 12 B = 252 B (0=全部开, 1..20=films) */
 .space 12 * 21, 0
mf_pfl_vals_end:
 .balign 4
mf_pshift_vals:                   /* 3 x 12 B = 36 B (0=关, 1=3张XPan, 2=4张APS-C) */
 .space 12 * 3, 0
mf_pshift_vals_end:
 .balign 4
mf_ptheme_vals:                   /* 2 x 12 B = 24 B (0=标准配色, 1=经典黑红) */
 .space 12 * 2, 0
mf_ptheme_vals_end:
 .balign 4
mf_phud_vals:                     /* 4 x 12 B = 48 B (0=标准, 1=曝光+张数, 2=仅曝光, 3=光学亮线) */
 .space 12 * 4, 0
mf_phud_vals_end:
 .balign 4
mf_pesnd_vals:                    /* 4 x 12 B = 48 B (0=关, 1=音效1, 2=音效2, 3=音效3) */
 .space 12 * 4, 0
mf_pesnd_vals_end:
 .balign 4
mf_pevol_vals:                    /* 6 x 12 B = 72 B (0..5 -> 1..6) */
 .space 12 * 6, 0
mf_pevol_vals_end:
 .balign 4
mf_phelps:                        /* (2 + 11 + 6 + 3 + 2 + 21 + 3 + 2 + 3 + 4 + 2 + 4 + 6) x 12 B = 69 x 12 = 828 B */
 .ifdef OM3_AIRDROP
 .space 12 * 71, 0
 .else
 .space 12 * 69, 0
 .endif
mf_phelps_end:
 .balign 4
mf_pickers:                       /* (96 + 10) x 36 B = 3816 B */
 .space 36 * (96 + MF_N), 0
mf_pickers_end:
 .balign 4
mf_g8:                            /* (416 + 10) x 24 B = 10224 B */
 .space 24 * (416 + MF_N), 0
mf_g8_end:
 .balign 4
mf_acts:                          /* 5 x 24 B = 120 B (OK actions for MF Assist: 3 stock + 2 ours) */
 .space 24 * 5, 0
mf_acts_end:
 .balign 4
 .ifdef OM3_AIRDROP

/* 6) Setup -> 5. Wireless / Wi-Fi (0xee: ord 5+1=6, lbl/hlp 7+1=8, vals 2+1=3, acts 7+1=8): */
wifi_ord:
 .space 2 * 6, 0
wifi_ord_end:
 .balign 4
wifi_labels:
 .space 12 * 8, 0
wifi_labels_end:
 .balign 4
wifi_helps:
 .space 12 * 8, 0
wifi_helps_end:
 .balign 4
wifi_vals:
 .space 8 * 3, 0
wifi_vals_end:
 .balign 4
wifi_acts:
 .space 24 * 8, 0
wifi_acts_end:
 .balign 4
cp_adbtn_vals:
 .space 12 * 2, 0
cp_adbtn_vals_end:
 .balign 4
mf_padbtn_vals:
 .space 12 * 2, 0
mf_padbtn_vals_end:
 .balign 4
 .endif

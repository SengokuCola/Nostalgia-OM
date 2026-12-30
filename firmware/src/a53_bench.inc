/* ============================================================================
 * OM-3 (E147) Cortex-A53 64-bit Plan B Direct 12-bit BAYER12 RAW-to-20MP-JPEG
 * Real-Shutter End-to-End Pipeline + 4-in-1 Hardware Telemetry Probe (v5)
 *
 * Enabled with --a53-bench (OM3_A53_BENCH=1) for active PHF rolls
 * or the legacy A53TEST.TXT diagnostic.
 *
 * Compute wake runs on the existing card worker once photo live view is up.
 * No change to 02_0106 (stock Cortex-A53 Linux 4.14.222).
 *
 * Flow:
 *   1. A validated saved PHF roll can prewarm compute power before S1.
 *      Half-press (`ph_card` -> `a53_bench_check`) still resolves the live
 *      roll and is the only path that initially arms capture.
 *   2. User takes 1 normal photo (`rec_raw_cic_start` -> `.hook_s2_bayer` ->
 *      `a53_bayer_hook`, ~35 ms!):
 *      Allocates 44 MiB Pool-3 (`0x02c00000 B`), 64-bit DMA-copies the REAL
 *      OM-3 sensor 12-bit BAYER12 frame (33,549,312 B) to Pool-3 +0, writes
 *      control page at +0x01fff000 ("RAW1", 0xcafebabe, fmt, actWH), signals
 *      `a53_job_ready = 1`. Camera's own stock photo saves normally!
 *   3. Background task (`lg_wk` -> `a53_bg_poll`, ~500 ms after capture, OFF
 *      shutter task -> ZERO watchdog risk!):
 *      - Loads A53BENCH.DAT (<= 96 KiB) into Pool-3 cached +0x02be0000 (ZERO
 *        .ext13 buffer bloat, ZERO cache overlap with JPEG output at +0x02000000!).
 *      - Boots Cortex-A53 Compute-Only (cmd=1, NO Wi-Fi).
 *      - Runs native 64-bit `a53raw64` on MN CPU 1 RPC over Port 14 -> renders
 *        full 20MP (5184x3888) Q92 film JPEG into Pool-3 +0x02000000 + runs
 *        4-in-1 hardware probes + sends report over Port 47.
 *      - Saves the rendered JPEG under DCIM and retires the display.
 *      - Frees Pool-3, rearms capture and stops the S2-to-ready clock.
 *      - Updates the film JPEG's EXIF if supported, then writes
 *        C:\OM3MOD\A53BENCH.BIN (128 B) and C:\OM3MOD\A53BENCH.TXT.
 * ============================================================================ */
.ifndef OM3_IS_CENTER_SHIFT
.section .hook_s2_bayer,"ax"
 call a53_bayer_hook,[d2,d3,a2,a3],80
.endif
.section .hook_a53_sget,"ax"
 jmp a53_sget_entry
 nop
.section .hook_a53_rv,"ax"
 jmp a53_rv_entry
 nop
 nop
.section .fb_runtime,"ax"
/* Boot-safe trampolines: suppress stock 1s RecView natively (sget(19)=0 & CapRev_RecView=0)
 * ONLY when SEC_READY bit 5 is set and A53_NO_RV == 1 (active PHF roll or A53TEST.TXT armed). Zero boot impact! */
a53_sget_entry:
 exthu d0
 cmp 19,d0
 bne 1f
 mov (SEC_READY),d1
 and 32,d1
 beq 1f
 jmp a53_sget_recview
1:
 call a53_sget_inner,[d2,d3,a2],20
 jmp a53_sget_ret
a53_rv_entry:
 mov (SEC_READY),d0
 and 32,d0
 beq 1f
 jmp a53_rv_val
1:
 mov (416,a0),d0
 retf [],0

 .balign 4
 .set A53_DIAG_UC,    a53_diag + 0x40000000
 .set A53_REP_UC,     a53_rep_buf + 0x40000000
 .set A53_TXT_UC,     a53_txt_buf + 0x40000000
 .set A53_PROG,       a53_prog + 0x40000000
 .set A53_HD_SEQ,     a53_hd_seq + 0x40000000
 .set A53_HD_BASE,    a53_hd_base + 0x40000000
 .set A53_DEFERRED,   a53_deferred + 0x40000000
 .set A53_EVF_PAGE,   a53_evf_page + 0x40000000
 .set A53_PREV_PTR,   a53_prev_ptr + 0x40000000
 .set A53_PREV_STAGE, a53_prev_stage + 0x40000000
 .set A53_FRAME_CNT,  a53_frame_cnt + 0x40000000
 .set A53_NO_RV,      a53_no_rv + 0x40000000
 .set A53_SWEEP,      a53_sweep + 0x40000000
 .set A53_VIS_PROG,   a53_vis_prog + 0x40000000
 .set A53_FILM_CAT,   a53_film_cat + 0x40000000
 .set A53_S2_REQ,     0x31543253    /* ctrl[40] = "S2T1", ctrl[41] = shot cookie */
 .set A53_S2_ACK,     0x4b4f3253    /* ctrl[40] = "S2OK" from renderer */
 .set A53_S2_PENDING, a53_s2_pending + 0x40000000
 .set A53_S2_TICK,    a53_s2_tick + 0x40000000
 .set A53_S2_STATE,   a53_s2_state + 0x40000000
 .set A53_S2_START,   a53_s2_start + 0x40000000

a53_sget_recview:
 mov (A53_NO_RV),d1
 cmp 0,d1
 beq 1f
 clr d0
 jmp a53_sget_ret
1:
 mov 19,d0
 call a53_sget_inner,[d2,d3,a2],20
 jmp a53_sget_ret

a53_rv_val:
 mov (A53_NO_RV),d0
 cmp 0,d0
 beq 1f
 clr d0
 retf [],0
1:
 mov (416,a0),d0
 retf [],0

 .set A53_UU_MAX,     98304         /* up to 96 KiB staged in Pool-3 +0x02be0000 (128 KiB window)! */
 .set A53_REP_MAX,    480           /* compact 512 B report buffer (a53raw64 stdout <= 200 B) */
 .set A53_POOL3_SZ,   0x02c00000    /* 44 MiB = 46,137,344 B (< 54.1 MiB proven safe!) */
 .set A53_CTRL_OFF,   0x01fff000    /* 4 KB control page between RAW & JPEG */
 .set A53_JPG_OFF,    0x02000000    /* 11.25 MiB JPEG output region */
 .set A53_JPG_MAX,    0x00b40000    /* 11,796,480 B max JPEG */
 .set A53_PACK_OFF,   0x02b40000    /* 256 KiB window (0x02b40000..0x02b80000) for P{00..19}.PHF v2 (221 KiB)! */
 .set A53_PACK_V1_LEN, 10240        /* legacy v1 PHF (81-band curves only) */
 .set A53_PACK_LEN,   226304        /* v2 PHF (10,240 B curves + 215,622 B pre-baked 33^3 LUT + 442 B pad) */
 .set A53_PACK_MAGIC, 0x46485041    /* "APHF" */
 .set A53_PREV_OFF,   0x02b80000    /* 320x240 YC422 (153,600 B) A53 final developed positive preview (PREV2)! */
 .set A53_BLOB_OFF,   0x02ba6000    /* 80x60 signed int8 (4,800 B) organic non-uniform speed map! */
 .set A53_PREV1_OFF,  0x02ba8000    /* 320x240 YC422 (153,600 B) MN Stage-1 rough RAW preview (PREV1, zero jump!) */
 .set A53_CMD_OFF,    0x02bd0000    /* 4 KB Port 14 cmd staging inside Pool-3 (0 B static RAM!) */
 .set A53_DAT_OFF,    0x02be0000    /* top 128 KB for A53BENCH.DAT staging (zero cache overlap!) */
 .set A53_RAW_ROWS,   3912
 .set A53_RAW_STRIDE, 8576
 .set A53_DMA_ROWS,   128

/* ----------------------------------------------------------------------------
 * a53_bayer_hook: intercepts rec_raw_cic_start (0x6055e5bc) ONLY ONCE when
 * a53_armed == 1. Always runs stock s2_cic_set first and preserves return d0!
 * Frame = 80: (4,sp)=src_lo, (8,sp)=src_hi, (12,sp)=cur_src, (16,sp)=cur_dst,
 *   (20,sp)=rem_rows, (24,sp)=chunk_bytes, (28,sp)=chunk_rows, (32,sp)=t0,
 *   (36,sp)=cic_ret, (40,sp)=fmt_pitch, (44,sp)=act_wh, (48,sp)=pool3_raw.
 * ---------------------------------------------------------------------------- */
a53_bayer_hook:
 mov a0,a2
 call s2_cic_set,[d2,d3,a2,a3],80
 mov d0,(36,sp)                     /* save stock return value */
 bra .Lbh_body

/* Shared entry called from s2_bayer_probe (when OM3_IS_CENTER_SHIFT is enabled)
 * AFTER stock s2_cic_set & s2_dng_on_frame have already run. a0 = original a2. */
a53_bayer_capture:
 mov a0,a2
 clr d0
 mov d0,(36,sp)

.Lbh_body:
.ifdef OM3_IS_CENTER_SHIFT
 mov (MF_CFG_SHIFT),d0
 cmp 0,d0
 bne .Lbh_ret                       /* Shift Mode owns this burst — do not intercept! */
.endif
 .ifdef OM3_AIRDROP
 mov (AD_RUNNING_UC),d0
 cmp 0,d0
 bne .Lbh_ret                       /* AirDrop owns Pool-3 right now -> never disarm a53_armed! */
 .endif
 mov (a53_armed+0x40000000),d0
 cmp 1,d0
 bne .Lbh_ret
 /* Film Box long-press OK turned filters OFF -> NEVER intercept shutter for physical film! */
 mov (FB_OFF),d0
 cmp 0,d0
 bne .Lbh_ret
 /* In multi-roll mode, trigger A53 ONLY when shooting an active physical roll with P{jj}.PHF! */
 mov (a53_multi_mode+0x40000000),d0
 cmp 1,d0
 bne .Lbh_legacy
 mov (ph_cur_slot),d0
 cmp 0,d0
 blt .Lbh_ret
 cmp 20,d0
 bge .Lbh_ret
 mov PH_HAS_PHF,a0
 movbu (d0,a0),d1
 cmp 1,d1
 bne .Lbh_ret
 mov d0,(a53_cap_slot+0x40000000)
 bra .Lbh_go
.Lbh_legacy:
 mov -1,d0
 mov d0,(a53_cap_slot+0x40000000)
.Lbh_go:
 clr d0
 mov d0,(a53_armed+0x40000000)      /* disarm until background develop finishes */
 call a53_latch_press,[],0          /* consume exactly one accepted S2 for this RAW */

 /* Extract real BAYER12 descriptor from cic_param */
 mov (180,a2),a0
 cmp 0,a0
 beq .Lbh_ret
 mov (a0),d0
 call s2_cic_param,[],0
 cmp 0,a0
 beq .Lbh_ret
 mov (0,a0),d0                      /* bayer_lo */
 cmp 0,d0
 beq .Lbh_ret
 mov d0,(12,sp)                     /* cur_src */
 mov (16,a0),d0
 mov d0,(40,sp)                     /* fmt_pitch */
 mov (20,a0),d0
 mov d0,(44,sp)                     /* act_wh */

 /* Allocate 44 MiB Pool-3 buffer (identical proven call as dng-stitch.inc) */
 mov 1,d0
 mov d0,(4,sp)
 mov 1433,d0
 mov d0,(8,sp)
 mov A53_POOL3_SZ,d0
 mov 2,d1
 mov a53_pool_name,a0
 mov 3,a1
 call s2_pool_alloc,[d2,d3,a2,a3],52
 cmp 0,d0
 .ifdef OM3_AIRDROP
 bne 1005f
 mov 1,d0
 mov d0,(a53_armed+0x40000000)      /* Pool-3 busy -> re-arm so next shot still gets physical film! */
 bra .Lbh_ret
1005:
 .else
 beq .Lbh_ret
 .endif
 mov d0,(48,sp)                     /* pool3_raw (uncached) */
 mov d0,(16,sp)                     /* cur_dst */

 /* 64-bit hardware DMA copy of all 3912 x 8576 B = 33,549,312 B (~35 ms!) */
 mov (USCLK),d0
 mov d0,(32,sp)
 mov A53_RAW_ROWS,d2
 mov d2,(20,sp)
.Lbh_dma:
 mov (20,sp),d2
 cmp 0,d2
 beq .Lbh_done
 mov A53_DMA_ROWS,d3
 cmp d3,d2
 bcc 1f
 mov d2,d3
1:
 mov d3,(28,sp)
 mov (12,sp),d0
 mov d0,(4,sp)                      /* src_lo */
 clr d0
 mov d0,(8,sp)                      /* src_hi = 0 */
 mov (16,sp),a0                     /* dst_lo */
 mov 0,a1                           /* dst_hi = 0 */
 mov A53_RAW_STRIDE,d0
 mulu d3,d0
 mov d0,(24,sp)                     /* chunk_bytes */
 call s2_dma_copy,[d2,a2],64
 exthu d0
 cmp 0,d0
 bne .Lbh_dma_err
 mov (24,sp),d0
 mov (12,sp),d1
 add d0,d1
 mov d1,(12,sp)
 mov (16,sp),d1
 add d0,d1
 mov d1,(16,sp)
 mov (20,sp),d2
 mov (28,sp),d3
 sub d3,d2
 mov d2,(20,sp)
 bra .Lbh_dma

.Lbh_dma_err:
 /* DMA error -> free Pool-3 cleanly and abort */
 mov 1,d0
 mov d0,(4,sp)
 mov 1454,d0
 mov d0,(8,sp)
 mov (48,sp),d0
 mov 2,d1
 mov a53_pool_name,a0
 mov 3,a1
 call s2_pool_free,[d2,d3,a2,a3],36
 bra .Lbh_ret

.Lbh_done:
 mov (32,sp),d0
 mov (USCLK),d1
 sub d1,d0
 and 0x7fffffff,d0
 mov d0,(a53_dma_us+0x40000000)

 /* Write Control Page at pool3_uncached + A53_CTRL_OFF (0x01fff000) */
 mov (48,sp),d0
 mov d0,(a53_cap_raw+0x40000000)
 cmp 0x80000000,d0
 bcc 2f
 add 0x40000000,d0
2:
 add A53_CTRL_OFF,d0
 mov d0,a0
 mov 0x52415731,d1                  /* "RAW1" */
 mov d1,(0,a0)
 mov 0xcafebabe,d1                  /* tag = REAL SHUTTER SENSOR RAW! */
 mov d1,(4,a0)
 mov (40,sp),d1
 mov d1,(8,a0)                      /* fmt_pitch */
 mov (44,sp),d1
 mov d1,(12,a0)                     /* act_wh */
 clr d1
 mov d1,(16,a0)                     /* wb_rb (filled in a53_bg_poll from ex_blk+0x18b6) */
 mov d1,(20,a0)                     /* wb_gg */
 mov d1,(24,a0)                     /* bl_rg (filled in a53_bg_poll from ex_blk+0x19a6) */
 mov d1,(28,a0)                     /* bl_gb */
 mov d1,(32,a0)                     /* wb_magic */
 mov d1,(36,a0)                     /* jpg_len */
 mov d1,(40,a0)                     /* jpg_chk */
 mov d1,(44,a0)                     /* cvac_magic */
 mov d1,(48,a0)                     /* ctrl[12] = live progress % (updated by A53) */
 mov d1,(52,a0)                     /* ctrl[13] = "PRV2" developed preview magic */
 mov d1,(56,a0)                     /* ctrl[14] = "APHF" pack magic (filled in a53_bg_poll) */
 mov d1,(152,a0)                    /* invalidate PANEL_READY, including on old DAT */
 mov 0x48445251,d1                  /* PANEL_REQUEST after the EXIF strings */
 mov d1,(148,a0)
 mov 0x53575251,d1                  /* SWEEP_REQUEST, ignored by still-only DAT */
 mov d1,(156,a0)
 call a53_request_time,[],0
 mov (a53_cap_slot+0x40000000),d1
 mov d1,(60,a0)                     /* ctrl[15] = active physical slot index (0..19 or -1) */
 mov 1,d1
 mov d1,(64,a0)                     /* ctrl[16] = live EXIF Orientation (1/3/6/8, filled from ex_blk+0x0012) */
 clr d1
 mov d1,(A53_PREV_PTR)
 mov d1,(A53_EVF_PAGE)
 mov d1,(A53_HD_BASE)
 mov d1,(A53_HD_SEQ)
 mov d1,(A53_PREV_STAGE)
 mov d1,(A53_FRAME_CNT)
 mov d1,(A53_SWEEP)
 mov 80,d1
 mov d1,(A53_VIS_PROG)
 call FLUSH,[d2,d3],16

 /* Engage full-screen pitch-black darkroom (5%) & arm background worker (500ms settle) */
 mov 5,d0
 mov d0,(A53_PROG)
 mov d0,(a53_bg_delay+0x40000000)
 mov 1,d0
 mov d0,(a53_job_ready+0x40000000)

.Lbh_ret:
 mov (36,sp),d0
 ret [d2,d3,a2,a3],80

/* ----------------------------------------------------------------------------
 * a53_mn_bench: 100K px MN10300 baseline
 * ---------------------------------------------------------------------------- */
a53_mn_bench:
 mov a53_mn_lut,a0
 clr d0
1:
 mov d0,d1
 add 17,d1
 movbu d1,(0,a0)
 inc a0
 inc d0
 cmp 256,d0
 bne 1b

 mov (USCLK),d0
 mov d0,(4,sp)
 clr d0
 mov d0,(8,sp)
 mov 100000,d3
 mov 0x13579bdf,d2
 mov a53_mn_lut,a2
2:
 mov d2,d0
 and 255,d0
 movbu (d0,a2),d0
 mov d2,d1
 lsr 8,d1
 and 255,d1
 movbu (d1,a2),d1
 mov d2,a0
 mov a0,a1
 lsr 16,d2
 and 255,d2
 movbu (d2,a2),d2
 mov a1,a3
 mov d0,a0
 mov d1,a1
 and 7,d0
 and 7,d1
 cmp d1,d0
 blt 3f
 mov a0,d0
 mov 5,d1
 mul d1,d0
 mov a1,d1
 mov d1,a0
 add d1,d1
 add a0,d1
 add d1,d0
 asr 3,d0
 bra 4f
3:
 mov a1,d0
 mov 5,d1
 mul d1,d0
 mov d2,d1
 add d1,d1
 add d2,d1
 add d1,d0
 asr 3,d0
4:
 mov (8,sp),d1
 add d0,d1
 mov d1,(8,sp)
 mov a3,d2
 add 0x0103070d,d2
 add -1,d3
 bne 2b

 mov (4,sp),d0
 mov (USCLK),d1
 sub d1,d0
 and 0x7fffffff,d0
 mov A53_DIAG_UC,a0
 mov (8,sp),d1
 mov d1,(64,a0)
 ret [d2,d3,a2,a3],36

/* ----------------------------------------------------------------------------
 * String / hex / decimal helpers
 * ---------------------------------------------------------------------------- */
a53_put_str:
1:
 movbu (0,a0),d0
 cmp 0,d0
 beq 2f
 movbu d0,(0,a1)
 inc a0
 inc a1
 bra 1b
2:
 ret [],0

a53_put_hex8:
 mov 8,d2
 mov d0,d3
 mov a53_hex_tbl,a0
1:
 mov d3,d0
 lsr 28,d0
 and 15,d0
 movbu (d0,a0),d0
 movbu d0,(0,a1)
 inc a1
 asl 4,d3
 add -1,d2
 bne 1b
 ret [d2,d3],16

a53_put_u32:
 mov sp,a0
 add 4,a0
 clr d2
1:
 mov 10,d1
 mov d0,d3
 clr d0
 mov d0,mdr
 divu d1,d3
 mov mdr,d0
 add 48,d0
 movbu d0,(d2,a0)
 inc d2
 mov d3,d0
 cmp 0,d0
 bne 1b
2:
 add -1,d2
 movbu (d2,a0),d0
 movbu d0,(0,a1)
 inc a1
 cmp 0,d2
 bne 2b
 ret [d2,d3],24

/* ----------------------------------------------------------------------------
 * a53_c1_run_cmd (runs on MN CPU 1)
 * ---------------------------------------------------------------------------- */
a53_c1_run_cmd:
 mov a0,(8,sp)
 mov d0,(12,sp)
 mov sp,a0
 add 16,a0
 mov 4096,d0
 call a53_isc_alloc,[],4
 cmp 0,d0
 bne 88f
 mov sp,a0
 add 16,a0
 call a53_isc_attach,[],4
 cmp 0,a0
 bge 10f
 cmp -7,a0
 blt 10f
 mov -11,d2
 bra 80f
10:
 mov a0,a1
 mov (8,sp),a2
 mov (12,sp),d3
 cmp 0,d3
 beq 12f
11:
 movbu (0,a2),d0
 movbu d0,(0,a1)
 inc a2
 inc a1
 add -1,d3
 bne 11b
12:
 clr d0
 movbu d0,(0,a1)
 call FLUSH,[d2,d3],16
 mov sp,a0
 add 16,a0
 call a53_isc_detach,[],4
 cmp 0,d0
 bge 13f
 mov -12,d2
 bra 80f
13:
 clr d0
 mov d0,(4,sp)
 mov 4,d0
 mov 14,d1
 mov sp,a0
 add 16,a0
 mov 24,a1
 call a53_isc_send,[d2],12
 cmp 0,d0
 bge 14f
 mov -13,d2
 bra 80f
14:
 mov 14,d0
 mov 0,a0
 clr d1
 call a53_isc_recv,[],4
 mov d0,d2
80:
 mov sp,a0
 add 16,a0
 call a53_isc_free,[],4
 mov d2,d0
 ret [d2,d3,a2,a3],64
88:
 mov -10,d0
 ret [d2,d3,a2,a3],64

/* ----------------------------------------------------------------------------
 * a53_cpu1_worker (runs on MN CPU 1 via a53_cpu_rpc)
 * Reads A53BENCH.DAT chunks from (a53_dat_uc+0x40000000) (Pool-3 +0x02be0000)!
 * ---------------------------------------------------------------------------- */
a53_cpu1_worker:
 movm [d2,d3,a2,a3],(sp)
 add -48,sp

 mov A53_DIAG_UC,a3
 mov (0x8050),d0
 mov d0,(68,a3)

 /* 10x Port 32 Heartbeat */
 mov (USCLK),d0
 mov d0,(8,sp)
 mov 10,d3
 clr d2
10:
 clr d0
 mov d0,(4,sp)
 mov 4,d0
 mov 32,d1
 mov 0,a0
 mov 0,a1
 call a53_isc_send,[d2],12
 cmp 0,d0
 blt 12f
 mov 32,d0
 mov 0,a0
 clr d1
 call a53_isc_recv,[],4
 cmp 0,d0
 blt 13f
 add -1,d3
 bne 10b
 bra 15f
12:
 mov -21,d2
 bra 15f
13:
 mov -22,d2
15:
 mov (8,sp),d0
 mov (USCLK),d1
 sub d1,d0
 and 0x7fffffff,d0
 mov d0,(36,a3)
 mov d2,(40,a3)
 cmp 0,d2
 bne 90f

 /* Warm fast-path: if /tmp/r4/a53raw64 is already unpacked on warm A53, skip 64 KB transfer! */
 mov (a53_film_loaded+0x40000000),d0
 cmp 1,d0
 beq 28f

 /* Transfer A53BENCH.DAT in 3072-byte chunks from Pool-3 uncached +0x02be0000 */
 mov (72,a3),d0
 cmp 0,d0
 beq 90f

 clr d0
 mov d0,(12,sp)
 mov (72,a3),d0
 mov d0,(16,sp)
20:
 mov (16,sp),d3
 cmp 3072,d3
 bls 21f
 mov 3072,d3
21:
 mov (a53_cmd_buf+0x40000000),a1
 mov a53_hdr_echo,a0
 call a53_put_str,[],0
 mov (a53_dat_uc+0x40000000),a0
 mov (12,sp),d0
 add d0,a0
 mov d3,d2
25:
 movbu (0,a0),d0
 movbu d0,(0,a1)
 inc a0
 inc a1
 add -1,d2
 bne 25b
 mov (12,sp),d0
 cmp 0,d0
 bne 26f
 mov a53_ftr_first,a0
 bra 27f
26:
 mov a53_ftr_app,a0
27:
 call a53_put_str,[],0
 clr d0
 movbu d0,(0,a1)

 mov a1,d0
 mov (a53_cmd_buf+0x40000000),a0
 sub a0,d0
 call a53_c1_run_cmd,[d2,d3,a2,a3],64
 cmp 0,d0
 blt 29f

 mov (88,a3),d0
 inc d0
 mov d0,(88,a3)
 mov (12,sp),d0
 add d3,d0
 mov d0,(12,sp)
 mov (16,sp),d0
 sub d3,d0
 mov d0,(16,sp)
 cmp 0,d0
 bne 20b

 /* Execute native 64-bit a53raw64 <POOL3_HEX> 02c00000 + a53send! */
 mov (a53_cmd_buf+0x40000000),a1
 mov a53_exec_pre,a0
 bra 285f
28:
 mov (a53_cmd_buf+0x40000000),a1
 mov a53_exec_warm,a0
285:
 call a53_put_str,[],0
 mov (100,a3),d0
 call a53_put_hex8,[d2,d3],16
 mov a53_exec_post,a0
 call a53_put_str,[],0
 clr d0
 movbu d0,(0,a1)

 mov (USCLK),d0
 mov d0,(8,sp)
 mov a1,d0
 mov (a53_cmd_buf+0x40000000),a0
 sub a0,d0
 call a53_c1_run_cmd,[d2,d3,a2,a3],64
 mov d0,(56,a3)
 cmp 0,d0
 blt 286f
 mov 1,d0
 mov d0,(a53_film_loaded+0x40000000)
286:
 mov (8,sp),d0
 mov (USCLK),d1
 sub d1,d0
 and 0x7fffffff,d0
 mov d0,(52,a3)

 /* Poll Port 47 for 24B report handle */
 mov 25,d3
30:
 mov 47,d0
 mov sp,a0
 add 20,a0
 mov 24,d1
 call a53_isc_poll,[d2],24
 mov d0,(92,a3)
 cmp 0,d0
 bge 32f
 mov 10,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 add -1,d3
 bne 30b
 bra 90f

32:
 mov sp,a0
 add 20,a0
 call a53_isc_attach,[],4
 cmp 0,a0
 bge 33f
 cmp -7,a0
 bge 38f
33:
 mov a0,d0
 cmp 0x80000000,d0
 bcc 335f
 add 0x40000000,d0
335:
 mov d0,a2
 mov (0,a2),d0
 mov d0,(96,a3)
 cmp 0x52333541,d0                  /* "A53R" */
 bne 37f
 mov (4,a2),d2
 cmp A53_REP_MAX,d2
 bls 34f
 mov A53_REP_MAX,d2
34:
 mov d2,(76,a3)
 cmp 0,d2
 beq 37f
 mov a2,a0
 add 16,a0
 mov A53_REP_UC,a1
 mov d2,d3
35:
 movbu (0,a0),d0
 movbu d0,(0,a1)
 inc a0
 inc a1
 add -1,d3
 bne 35b
37:
 mov sp,a0
 add 20,a0
 call a53_isc_detach,[],4
38:
 mov sp,a0
 add 20,a0
 call a53_isc_free,[],4
 bra 90f

29:
 mov d0,(56,a3)

90:
 mov 1,d0
 mov d0,(80,a3)
 ret [d2,d3,a2,a3],64

/* ----------------------------------------------------------------------------
 * a53_bench_check: called from ph_card on half-press (< 0.5 ms!).
 * Auto-arms multi-roll A53 engine when BOTH PHYS.BIN and A53BENCH.DAT exist on SD,
 * or legacy single-roll test mode when A53TEST.TXT exists.
 * Dynamically syncs A53_NO_RV so stock RecView is suppressed ONLY on physical PHF rolls!
 * ---------------------------------------------------------------------------- */
a53_bench_check:
 movbu (a53_done),d0
 cmp 0,d0
 bne 50f
 mov 1,d0
 movbu d0,(a53_done)

 /* Multi-roll mode: PHYS.BIN loaded AND C:\OM3MOD\A53BENCH.DAT present on card */
 movbu (PH_HAVE),d0
 cmp 1,d0
 bne 5f
 mov a53_uu_path,a0
 mov gd_mode,a1
 call fopen,[],4
 cmp 0,a0
 beq 5f
 call fclose,[d2,a2,a3],16
 mov 1,d0
 mov d0,(a53_multi_mode+0x40000000)
 bra 8f

5:
 /* Fallback: legacy A53TEST.TXT trigger */
 mov a53_trig_path,a0
 mov gd_mode,a1
 call fopen,[],4
 cmp 0,a0
 beq 99f
 call fclose,[d2,a2,a3],16
 clr d0
 mov d0,(a53_multi_mode+0x40000000)

8:
 /* Ensure lg_wk background worker task is running (even without DEBUG.TXT!) */
 mov (lg_tid),d0
 cmp 0,d0
 bgt 10f
 call lg_mkw,[d2,d3,a2,a3],32
10:
 mov 1,d0
 mov d0,(a53_armed+0x40000000)

50:
 /* If PHYS.BIN became ready after initial check, upgrade cleanly to multi-roll mode! */
 mov (a53_multi_mode+0x40000000),d0
 cmp 1,d0
 beq 51f
 movbu (PH_HAVE),d0
 cmp 1,d0
 bne 51f
 mov a53_uu_path,a0
 mov gd_mode,a1
 call fopen,[],4
 cmp 0,a0
 beq 51f
 call fclose,[d2,a2,a3],16
 mov 1,d0
 mov d0,(a53_multi_mode+0x40000000)
51:
 /* Sync A53_NO_RV dynamically on every half-press (NEVER suppress RecView during Shift Mode or FB_OFF!) */
.ifdef OM3_IS_CENTER_SHIFT
 mov (MF_CFG_SHIFT),d0
 cmp 0,d0
 beq 52f
 clr d0
 mov d0,(A53_NO_RV)
 bra 99f
52:
.endif
 mov (FB_OFF),d0
 cmp 0,d0
 beq 53f
 clr d0
 mov d0,(A53_NO_RV)
 bra 99f
53:
 mov (a53_multi_mode+0x40000000),d0
 cmp 1,d0
 bne 60f
 clr d1
 mov (ph_cur_slot),d0
 cmp 0,d0
 blt 55f
 cmp 20,d0
 bge 55f
 mov PH_HAS_PHF,a0
 movbu (d0,a0),d1
55:
 mov d1,(A53_NO_RV)
 bra 99f
60:
 mov (a53_armed+0x40000000),d0
 cmp 1,d0
 bne 99f
 mov d0,(A53_NO_RV)
99:
 ret [d2,d3,a2,a3],40

/* Read the saved roll without running mf_ld, touching DISPLAY or publishing
 * ph_cur_slot. A v11 record has no film enable or slot, so wait for S1.
 * Return 1 only for the same enabled physical roll in Store M and PHYS.BIN. */
a53_boot_roll:
 movbu (UB_BUSY),d0
 movbu (mf_pend),d1
 or d1,d0
 movbu (mf_film_busy),d1
 or d1,d0
 bne 9f
 mov (MF_CFG_FILMEN),d0
 cmp 1,d0
 bne 9f
 mov MF_C,a3
 mov (a3),d0
 cmp MF_MAGIC,d0
 bne 9f
 movhu (4,a3),d0
 movhu (6,a3),d2
 cmp MF_VER,d0
 bne 1f
 cmp MF_LEN,d2
 bne 9f
 bra 2f
1:
 /* mf_ld still reads v13. Keep the same validated roll hint after
  * MF_VER moved to v14, without accepting a truncated v14 record. */
 cmp 13,d0
 bne 4f
 cmp 92,d2
 bne 9f
 bra 2f
4:
 cmp 12,d0
 bne 9f
 cmp 88,d2
 bne 9f
2:
 mov (36,a3),d0                    /* saved Shift mode */
 cmp 0,d0
 bne 9f
 mov (72,a3),d0
 cmp 1,d0
 bne 9f
 mov (84,a3),d3
 add -1,d3
 cmp 20,d3
 bcc 9f
 mov (32,a3),d0
 lsr d3,d0
 btst 1,d0
 beq 9f
 mov PH_ACTIVE,a0
 movbu (d3,a0),d0
 cmp 1,d0
 bne 9f
 mov PH_HAS_PHF,a0
 movbu (d3,a0),d0
 cmp 1,d0
 bne 9f
 mov (FB_LAST),d0
 cmp 0,d0
 beq 3f
 add -1,d0
 cmp d3,d0
 bne 9f
3:
 mov -1,d0
 mov MF_C+12,a0
 mov d2,d1
 add -12,d1
 call sd_crc,[d2,d3],12
 not d0
 mov (8,a3),d1
 cmp d1,d0
 bne 9f
 mov 1,d0
 ret [d2,d3,a2,a3],20
9:
 clr d0
 ret [d2,d3,a2,a3],20

/* ----------------------------------------------------------------------------
 * a53_bg_poll: called every 100ms from lg_wk, outside the shutter and GUI tasks.
 * When a53_job_ready == 1, waits five polls, wakes A53 if needed, renders
 * the 20MP image and writes the DCF JPEG. State 2 keeps the shutter
 * gated until the display and Pool-3 are both free, including on retries.
 * Frame = 64: (4,sp)/(8,sp)=outgoing args, (12,sp)=t0, (16,sp)=pool3_cached.
 * ---------------------------------------------------------------------------- */
a53_bg_poll:
 .ifdef OM3_AIRDROP
 call ad_btn_sync,[d2,d3,a2,a3],28
 mov (a53_job_ready+0x40000000),d0
 cmp 2,d0
 bne 1006f
 mov (AD_REQ_UC),d0
 cmp 0,d0
 beq a53_drain
 call fs_clear,[d2,d3,a2,a3],24
 bra a53_drain
1006:
 cmp 1,d0
 beq 1007f
 mov (AD_REQ_UC),d0
 cmp 0,d0
 beq .Lbg_prewarm
 movhu (LG_GUI),d0
 cmp 0x0801,d0
 bne .Lbg_prewarm
 call ad_session_run,[d2,d3,a2,a3],72
 bra 99f
1007:
 .else
 mov (a53_job_ready+0x40000000),d0
 cmp 2,d0
 beq a53_drain
 cmp 1,d0
 bne .Lbg_prewarm
 .endif
 mov (a53_bg_delay+0x40000000),d0
 cmp 0,d0
 beq 1f
 add -1,d0
 mov d0,(a53_bg_delay+0x40000000)
 bra 99f
.Lbg_prewarm:
 mov (a53_armed+0x40000000),d0
 cmp 1,d0
 beq .Lpw_live
 /* S1 permanently retires the boot hint. Capture also clears armed
  * before publishing job_ready and must not switch power in that gap. */
 movbu (a53_done),d0
 cmp 0,d0
 bne 99f
 mov (SECBITS),d0
 and 0x3ff,d0
 cmp 0x3ff,d0
 bne 99f
 movbu (UI_PSW),d0
 cmp 2,d0
 bne .Lpw_off
 movhu (LG_GUI),d0
 cmp 0x0801,d0
 bne 99f
 mov (FB_SLOT),d0
 cmp 0,d0
 bne 99f
 mov (MS_A),d0
 cmp 61440,d0
 beq .Lpw_live
 mov (MS_B),d0
 cmp 61440,d0
 beq .Lpw_live
 mov (MS_C),d0
 cmp 61440,d0
 bne .Lpw_off
.Lpw_live:
 movbu (PH_HAVE),d0
 cmp 1,d0
 bne .Lpw_off
 mov (FB_OFF),d0
 cmp 0,d0
 bne .Lpw_off
.ifdef OM3_IS_CENTER_SHIFT
 mov (MF_CFG_SHIFT),d0
 cmp 0,d0
 bne .Lpw_off
.endif
 mov (a53_armed+0x40000000),d0
 cmp 1,d0
 beq .Lpw_slot
 movbu (a53_done),d0
 cmp 0,d0
 bne 99f
 call a53_boot_roll,[d2,d3,a2,a3],20
 cmp 1,d0
 bne .Lpw_off
 /* Probe DAT once on the worker. Recheck eligibility on the next poll
  * before asking for power. S1 still probes independently on failure. */
 mov (a53_boot_dat+0x40000000),d0
 cmp 1,d0
 beq .Lpw_boot_ready
 cmp 0,d0
 bne 99f
 mov a53_uu_path,a0
 mov gd_mode,a1
 call fopen,[],4
 mov 2,d0
 cmp 0,a0
 beq .Lpw_dat_result
 call fclose,[d2,a2,a3],16
 mov 1,d0
.Lpw_dat_result:
 mov d0,(a53_boot_dat+0x40000000)
 bra 99f
.Lpw_boot_ready:
 /* Do not adopt a chip that another camera service already powered up. */
 movbu (0xa32a8749),d0
 cmp 0,d0
 bne 99f
 movhu (a53_pwr_qid),d0
 exth d0
 cmp 0,d0
 ble 99f
 movbu (a53_done),d0
 cmp 0,d0
 bne 99f
 /* One speculative wake per boot. Never keep poking a slow or absent
  * device. S1 can retry immediately if the power status is still cold. */
 mov 3,d0
 mov d0,(a53_boot_dat+0x40000000)
 bra .Lpw_request
.Lpw_slot:
 mov (ph_cur_slot),d0
 cmp 0,d0
 blt .Lpw_off
 cmp 20,d0
 bge .Lpw_off
 mov PH_HAS_PHF,a0
 movbu (d0,a0),d1
 cmp 1,d1
 bne .Lpw_off
 /* Request compute-only power on the first idle poll after S1. Only a
  * failed power-up needs the 1.5 s backoff. Leave the shutter task free. */
 movbu (0xa32a8749),d0
 cmp 0,d0
 beq .Lpw_wait
 clr d0
 mov d0,(a53_pw_cnt+0x40000000)
 mov 1,d0
 mov d0,(a53_pw_state+0x40000000)
 bra 99f
.Lpw_wait:
 mov (a53_pw_cnt+0x40000000),d0
 cmp 0,d0
 beq .Lpw_start
 add -1,d0
 mov d0,(a53_pw_cnt+0x40000000)
 bra 99f
.Lpw_start:
 mov 14,d0
 mov d0,(a53_pw_cnt+0x40000000)
.Lpw_request:
 clr d0
 mov d0,(a53_film_loaded+0x40000000)
 movhu (a53_pwr_qid),d0
 exth d0
 mov 1,d1
 mov 0,a0
a53_compute_wake:
 call a53_pwr_sync,[d2,d3,a2,a3],72
 mov 1,d0
 mov d0,(a53_pw_state+0x40000000)
 bra 99f
.Lpw_off:
 clr d0
 mov d0,(a53_pw_cnt+0x40000000)
 mov (a53_pw_state+0x40000000),d0
 cmp 1,d0
 bne 99f
 clr d0
 mov d0,(a53_pw_state+0x40000000)
 mov d0,(a53_film_loaded+0x40000000)
 movbu (0xa32a8749),d0
 cmp 0,d0
 beq 99f
 movhu (a53_pwr_qid),d0
 exth d0
 clr d1
 mov 0,a0
 call a53_pwr_sync,[d2,d3,a2,a3],72
 bra 99f
1:
 clr d0
 mov d0,(a53_job_ready+0x40000000)
 mov (USCLK),d0
 mov d0,(44,sp)                     /* prep_t0: measure total MN prep before A53 dispatch */

 /* Zero 128-byte diag record & fill v5 header + captured Pool-3 metadata */
 mov A53_DIAG_UC,a3
 clr d0
 mov 32,d1
 mov a3,a0
2:
 mov d0,(0,a0)
 add 4,a0
 add -1,d1
 bne 2b
 mov 0x42333541,d0                  /* "A53B" */
 mov d0,(0,a3)
 mov 5,d0
 mov d0,(4,a3)                      /* version = 5 (REAL SHUTTER 20MP RAW->JPEG) */
 mov (a53_cap_raw+0x40000000),d0
 mov d0,(100,a3)                    /* diag.pool3_raw */
 mov (a53_dma_us+0x40000000),d0
 mov d0,(44,a3)                     /* diag.us_dma (replaces ntest slot!) */

 /* Compute cached & uncached aliases for Pool-3 */
 mov (100,a3),d0
 mov d0,d1
 cmp 0xa0000000,d1
 bcs 3f
 cmp 0xc0000000,d1
 bcc 3f
 add -0x40000000,d1                 /* 0xab... -> 0x6b... cached alias for DMA fread/fwrite! */
3:
 mov d1,(16,sp)                     /* pool3_cached */
 mov d1,d2
 add A53_CMD_OFF,d2
 mov d2,(a53_cmd_buf+0x40000000)    /* cached 4 KB Port 14 cmd staging inside Pool-3 */
 cmp 0x80000000,d0
 bcc 4f
 add 0x40000000,d0                  /* uncached alias */
4:
 mov d0,d2
 add A53_DAT_OFF,d2
 mov d2,(a53_dat_uc+0x40000000)     /* uncached ptr to A53BENCH.DAT staging */

 /* Copy live camera WB_RBLevels (ex_blk+0x18b6) & BlackLevel2 (ex_blk+0x19a6)
  * into Pool-3 control page +16..+28 for 1:1 LookLab asShot WB & black level! */
 mov d0,a0
 add A53_CTRL_OFF,a0                /* a0 = pool3_uc + 0x01fff000 */
 mov a0,(20,sp)                     /* save ctrl_uc for live progress polling */
a53_copy_exif:
 mov (ex_blk),a1
 cmp 0x60000000,a1
 bcs 5f
 cmp 0xc0000000,a1
 bcc 5f
 movhu (0x18b6,a1),d1               /* wbR_q8 */
 movhu (0x18b8,a1),d2               /* wbB_q8 */
 asl 16,d2
 or d2,d1
 mov d1,(16,a0)                     /* ctrl[4] = (wbB << 16) | wbR */
 movhu (0x18ba,a1),d1               /* wbG1_q8 */
 movhu (0x18bc,a1),d2               /* wbG2_q8 */
 asl 16,d2
 or d2,d1
 mov d1,(20,a0)                     /* ctrl[5] = (wbG2 << 16) | wbG1 */
 movhu (0x19a6,a1),d1               /* blR */
 movhu (0x19a8,a1),d2               /* blGr */
 asl 16,d2
 or d2,d1
 mov d1,(24,a0)                     /* ctrl[6] = (blGr << 16) | blR */
 movhu (0x19aa,a1),d1               /* blGb */
 movhu (0x19ac,a1),d2               /* blB */
 asl 16,d2
 or d2,d1
 mov d1,(28,a0)                     /* ctrl[7] = (blB << 16) | blGb */
 movhu (0x0012,a1),d1               /* live camera EXIF Orientation (0x0112: 1/3/6/8) */
 /* Older A53 engines read only the low half. The capture hook resets the
  * entire word to 1 each shot, so missing EXIF cannot reuse a date tag. */
 mov (MF_CFG_DATE),d2
 cmp 1,d2
 bne 50f
 or 0x44540000,d1                   /* "DT" = expose date on physical film */
50:
 mov d1,(64,a0)                     /* ctrl[16] = date tag | Orientation */
 /* Copy live camera ExposureTime, FNumber, FocalLength, ISO, DateTimeOriginal & LensModel! */
 mov (0x1038,a1),d1; mov d1,(68,a0) /* ctrl[17] = ExposureTime num */
 mov (0x103c,a1),d1; mov d1,(72,a0) /* ctrl[18] = ExposureTime den */
 mov (0x1060,a1),d1; mov d1,(76,a0) /* ctrl[19] = FNumber num */
 mov (0x1064,a1),d1; mov d1,(80,a0) /* ctrl[20] = FNumber den */
 mov (0x1058,a1),d1; mov d1,(84,a0) /* ctrl[21] = FocalLength num */
 mov (0x105c,a1),d1; mov d1,(88,a0) /* ctrl[22] = FocalLength den */
 movhu (0x106a,a1),d1; mov d1,(92,a0) /* ctrl[23] = ISOSpeedRatings */
 /* DateTimeOriginal (20 B at ex_blk+0x0ff9 -> ctrl+96, byte-copied for odd alignment) */
 mov a1,a2; add 0x0ff9,a2
 mov a0,a3; add 96,a3
 mov 20,d2
51:
 movbu (a2),d1; movbu d1,(a3)
 inc a2; inc a3; add -1,d2; bne 51b
 /* LensModel (32 B at ex_blk+0x10d8 -> ctrl+116) */
 mov a1,a2; add 0x10d8,a2
 mov a0,a3; add 116,a3
 mov 32,d2
52:
 movbu (a2),d1; movbu d1,(a3)
 inc a2; inc a3; add -1,d2; bne 52b
 mov A53_DIAG_UC,a3                 /* restore a3 = A53_DIAG_UC! */
5:
a53_copy_exif_done:
 /* Build instant 320x240 YC422 real-photo latent map from Pool-3 BAYER12 (~6 ms!)
  * so darkroom silver-halide noise follows the EXACT photo distribution from 8% onward! */
 mov (20,sp),a0
 mov (16,a0),d0                     /* ctrl[4] = (wbB << 16) | wbR */
 mov d0,d1
 lsr 16,d1                          /* wbB_q8 */
 exthu d0                           /* wbR_q8 */
 mov (16,sp),a0                     /* pool3_cached (RAW) */
 mov (16,sp),a1
 add A53_PREV1_OFF,a1               /* pool3_cached + 0x02ba8000 (PREV1: Stage-1 rough RAW, isolated from A53 PREV2!) */
 call a53_build_raw_prev,[d2,d3,a2,a3],64
 mov (16,sp),a0
 add A53_BLOB_OFF,a0                /* pool3_cached + 0x02ba6000 (80x60 organic speed map) */
 call a53_build_blob_map,[d2,d3,a2,a3],64
 call FLUSH,[d2,d3],16
 /* Defer enabling heavy 30fps .Ldr_c41_bath (A53_PREV_PTR) until AFTER PHF load + CRC + A53 dispatch
  * so the high-priority display task does NOT starve low-priority lg_wk on CPU 0! */

 /* Phase 1: Skip legacy 1.35s a53_mn_bench; skip A53BENCH.DAT read only when A53 is ON & warm-loaded! */
 movbu (0xa32a8749),d0
 cmp 0,d0
 beq 14f
 mov (a53_film_loaded+0x40000000),d0
 cmp 1,d0
 beq 15f
14:
 /* Load A53BENCH.DAT (<= 96 KiB) into pool3_cached + A53_DAT_OFF + FLUSH! */
 mov a53_uu_path,a0
 mov gd_mode,a1
 call fopen,[],4
 cmp 0,a0
 beq 20f
 mov 1,d0
 mov d0,(84,a3)
 mov a0,a2
 mov (16,sp),a0
 add A53_DAT_OFF,a0                 /* CACHED 0x6xxxxxxx + 0x02be0000 (ZERO overlap w/ JPEG!) */
 mov 1,d0
 mov A53_UU_MAX,d1
 mov a2,a1
 call fread,[d2,d3,a2,a3],24
 mov d0,(72,a3)
 mov a2,a0
 call fclose,[d2,a2,a3],16
 call FLUSH,[d2,d3],16
15:

 /* Multi-roll: load active slot's P{jj}.PHF (v2 226,304 B or legacy v1 10,240 B) into Pool-3 +0x02b40000 & set ctrl[14]="APHF"! */
 mov 1,d0
 mov d0,(a53_phf_dbg+0x40000000)
 mov (a53_cap_slot+0x40000000),d2
 mov d2,(a53_phf_dbg+0x40000004)
 clr d0
 mov d0,(a53_phf_dbg+0x40000008)
 mov d0,(a53_phf_dbg+0x4000000c)
 mov d0,(a53_phf_dbg+0x40000010)
 cmp 0,d2
 blt 20f
 cmp 20,d2
 bge 20f
 mov d2,d0
 clr d3
16:
 cmp 10,d0
 bcs 17f
 add -10,d0
 inc d3
 bra 16b
17:
 add 48,d3
 add 48,d0
 mov a53_phf_path,a0
 movbu d3,(11,a0)
 movbu d0,(12,a0)
 mov gd_mode,a1
 call fopen,[],4
 cmp 0,a0
 beq 20f
 mov 2,d0
 mov d0,(a53_phf_dbg+0x40000000)
 mov a0,a2                          /* a2 = fp */
 mov (16,sp),a0
 add A53_PACK_OFF,a0                /* pool3_cached + 0x02b40000 */
 mov a0,(28,sp)                     /* cur_dst */
 clr d3                             /* total_read = 0 */
18:
 mov A53_PACK_LEN + 1,d1
 sub d3,d1                          /* remaining */
 cmp 0,d1
 ble 19f
 cmp 32768,d1
 bls 181f
 mov 32768,d1                       /* safe 32 KiB chunk read */
181:
 mov (28,sp),a0                     /* cur_dst */
 mov 1,d0
 mov a2,a1                          /* fp */
 call fread,[d2,d3,a2,a3],24
 cmp 0,d0
 ble 19f
 add d0,d3                          /* total_read += n */
 mov (28,sp),a0
 add d0,a0
 mov a0,(28,sp)
 bra 18b
19:
 mov d3,(24,sp)                     /* preserve total_read across fclose & FLUSH! */
 mov d3,(a53_phf_dbg+0x40000008)
 mov 3,d0
 mov d0,(a53_phf_dbg+0x40000000)
 mov a2,a0
 call fclose,[d2,a2,a3],16
 mov (24,sp),d3
 cmp A53_PACK_LEN,d3
 beq 191f
 cmp A53_PACK_V1_LEN,d3
 bne 20f
191:
 mov 4,d0
 mov d0,(a53_phf_dbg+0x40000000)
 /* Flush MN D-cache to DRAM first, then verify CRC-32 via UNCACHED Pool-3 ptr so stale
  * MN D-cache from a previous roll at the same Pool-3 address can NEVER break CRC! */
 call FLUSH,[d2,d3],16
 mov -1,d0
 mov (100,a3),a0                    /* pool3_raw (uncached 0xae.../0xab...) */
 add A53_PACK_OFF,a0
 mov (24,sp),d1                     /* actual PHF length (v2=226304 B or v1=10240 B) */
 call sd_crc,[d2,d3],12
 not d0
 mov d0,(a53_phf_dbg+0x4000000c)
 mov d2,d1
 asl 6,d1
 add 32,d1
 mov ph_buf,a1
 add d1,a1
 mov (32,a1),d1
 mov d1,(a53_phf_dbg+0x40000010)
 mov 5,d3
 mov d3,(a53_phf_dbg+0x40000000)
 cmp d1,d0
 bne 20f
 mov (20,sp),a0                     /* ctrl_uc */
 mov A53_PACK_MAGIC,d0              /* "APHF" */
 mov d0,(56,a0)
 mov d2,(60,a0)                     /* active slot index */
 mov 6,d0
 mov d0,(a53_phf_dbg+0x40000000)
 /* Record stock category (0=C-41 neg, 1=E-6 slide, 2=ECN-2 cinema, 3=instant) for darkroom bath! */
 mov (100,a3),a0
 add A53_PACK_OFF,a0
 movbu (12,a0),d0
 cmp 4,d0
 bcs 192f
 clr d0
192:
 mov d0,(A53_FILM_CAT)

20:
 /* Phase 2: Power ON Cortex-A53 Compute-Only (cmd = 1, NO Wi-Fi) if not already warm */
 mov 8,d0
 mov d0,(A53_PROG)
 movbu (0xa32a8749),d0
 cmp 0,d0
 bne 21f                            /* already warm (from Film or Shift) — reuse immediately! */
 clr d0
 mov d0,(a53_film_loaded+0x40000000) /* cold boot: /tmp/r4 not unpacked yet */
 mov (USCLK),d0
 mov d0,(12,sp)
 movhu (a53_pwr_qid),d0
 exth d0
 mov 1,d1
 mov 0,a0
 call a53_pwr_sync,[d2,d3,a2,a3],72
 mov d0,(20,a3)
 mov (12,sp),d0
 mov (USCLK),d1
 sub d1,d0
 and 0x7fffffff,d0
 mov d0,(16,a3)

 movbu (0xa32a8749),d0
 cmp 0,d0
 beq 40f
21:

 /* Phase 3 & 4: Dispatch a53_cpu1_worker onto MN CPU 1 */
 mov (44,sp),d0
 mov (USCLK),d1
 sub d1,d0
 and 0x7fffffff,d0
 mov d0,(12,a3)                     /* diag[3] = total MN prep + boot us before A53 dispatch */
 mov 15,d0
 mov d0,(A53_PROG)
 clr d0
 mov d0,(80,a3)
 call FLUSH,[d2,d3],16
 mov 1,d0
 mov a53_cpu1_worker,a0
 mov 0,a1
 call a53_cpu_rpc,[d2,d3,a2,a3],56
 mov d0,(28,a3)
 cmp 0,d0
 bne 40f

 /* A53 is now running on separate Cortex-A53 chip -> engage silky 30fps Stage-1 developer bath! */
 mov 1,d0
 mov d0,(A53_PREV_STAGE)
 mov (16,sp),d0
 add A53_PREV_OFF,d0
 mov d0,(A53_PREV_PTR)

 /* Wait up to 45 seconds (2250 x 20ms) for 64-bit A53 render + JPEG encode, polling live ctrl[12]! */
 mov 2250,d2
30:
 mov (20,sp),a0
 mov (48,a0),d0                     /* live A53 progress 16..95% */
 cmp 16,d0
 bcs 31f
 cmp 95,d0
 bhi 31f
 mov d0,(A53_PROG)
31:
 /* Check if A53 published TRUE Kodak Gold 200 320x240 developed preview ("PRV2")! */
 mov (20,sp),a0
 mov (52,a0),d0
 cmp 0x50525632,d0                  /* "PRV2" */
 bne 32f
 mov (A53_PREV_STAGE),d0
 cmp 2,d0
 beq 32f
 call FLUSH,[d2,d3],16              /* refresh CPU0/DISPLAY cache to see A53's Kodak Gold print! */
 mov (20,sp),a0
 call a53_hd_publish,[],0
 mov 2,d0
 mov d0,(A53_PREV_STAGE)
32:
 mov (80,a3),d0
 cmp 0,d0
 bne 40f
 mov 20,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 add -1,d2
 bne 30b
 mov 1,d0
 mov d0,(32,a3)

40:
 /* Phase 4C: Verify "64OK" + jpg_len from uncached Pool-3 control page! */
 mov (100,a3),d0
 cmp 0x80000000,d0
 bcc 41f
 add 0x40000000,d0
41:
 add A53_CTRL_OFF,d0
 mov d0,a0
 mov (32,a0),d1
 mov d1,(104,a3)                    /* diag.wb_magic ("64OK") */
 mov (36,a0),d1
 mov d1,(108,a3)                    /* diag.jpg_len */
 mov (40,a0),d1
 mov d1,(112,a3)                    /* diag.jpg_chk */
 mov (44,a0),d1
 mov d1,(120,a3)                    /* diag.cvac_magic ("CVCK") */

 /* If valid 20MP DCF JPEG rendered -> write brand-new C:\DCIM\299OMSYS\P299NNNN.JPG
  * via os_fopen_ex("wd", 128) + dcf_regist_file(fp) so it opens IMMEDIATELY in Playback! */
 mov (104,a3),d0
 cmp 0x36344f4b,d0                  /* "64OK" */
 bne 44f
 mov (108,a3),d2                    /* jpg_len */
 cmp 0,d2
 beq 44f
 cmp A53_JPG_MAX,d2
 bhi 44f
 mov d2,(24,sp)                     /* save jpg_len across DCF lookup calls */

 mov 96,d0
 mov d0,(A53_PROG)
 mov (USCLK),d0
 mov d0,(12,sp)
 call FLUSH,[d2,d3],16              /* ensure clean MN cache before DMA fwrite */

 /* 1. Query live PlayDB newest folder (dnode+22, e.g. 300) & fnode (last_fnode) */
 mov (a53_dcf_seq+0x40000000),d3    /* fallback sequence */
 mov 299,d0
 mov d0,(28,sp)                     /* fallback dir_num = 299 */
 clr d0
 mov d0,(32,sp)                     /* inc_mode = 0 */
 mov 0x20000000,d1
 mov d1,(36,sp)                     /* default fallback tag = empty card */
 mov d0,(a53_dcf_last+0x40000000)
 call dcffnode_count,[d2,d3,a2],24
 cmp 0,d0
 beq 42f
 mov d0,d1                          /* 1-indexed: count = newest photo! */
 clr d0
 call dcffnode_get,[d2,d3,a2,a3],36
 cmp 0,a0
 beq 42f
 mov a0,a2                          /* a2 = last_fnode */
 mov (8,a2),a1                      /* dnode */
 cmp 0,a1
 beq 415f
 movhu (22,a1),d0                   /* live 3-digit DCF folder (100..999, e.g. 300) */
 cmp 100,d0
 bcs 415f
 cmp 1000,d0
 bcc 415f
 mov d0,(28,sp)
415:
 movhu (38,a2),d0                   /* newest DCF 4-digit file number (1..9999) */
 mov d0,(a53_dcf_last+0x40000000)
 cmp 1,d0
 bcs 416f
 cmp 9999,d0
 bcc 416f
 mov d0,d3                          /* always adopt live newest number in active folder! */
416:
 /* 1B. Native Stock OM-3 Incremental DCF Allocation: dcfnum_exec(cmd=1, DCFNUM_RECNUM) */
 mov (8,a2),a1                      /* a1 = last_dnode */
 cmp 0,a1
 beq 42f
 mov a53_dcf_req,a0
 clr d0
 mov 16,d1                          /* zero full 64-byte dcfnum_req */
417:
 mov d0,(0,a0)
 add 4,a0
 add -1,d1
 bne 417b
 mov a53_dcf_req,a0
 mov 1,d0
 movhu d0,(0,a0)                    /* req.cmd = DCFNUM_RECNUM (1) */
 mov (52,a2),d0
 mov d0,(16,a0)                     /* req+16 = last_fnode+52 */
 mov (56,a2),d0
 mov d0,(20,a0)                     /* req+20 = last_fnode+56 (FAT/DOS timestamp) */
 add 7,a0
 add 11,a1
 mov 8,d1                           /* req+7..14 = dnode+11..18 (folder suffix) */
418:
 movbu (a1),d0
 movbu d0,(a0)
 inc a1
 inc a0
 add -1,d1
 bne 418b
 mov a53_dcf_req,a0
 call dcfnum_exec,[d2,d3,a2,a3],36
 exthu d0
 cmp 0,d0
 beq 419f
 and 0xff,d0
 asl 8,d0
 or 0x11000000,d0
 mov d0,(36,sp)                     /* tag RECNUM error -> fallback */
 bra 42f
419:
 mov a53_dcf_req,a0
 mov (24,a0),a2                     /* a2 = newly allocated fnode* */
 cmp 0,a2
 beq 4195f
 mov (8,a2),a1                      /* a1 = fnode->dnode */
 cmp 0,a1
 beq 4195f
 movhu (22,a1),d0                   /* dir_num (100..999) */
 cmp 100,d0
 bcs 4195f
 cmp 1000,d0
 bcc 4195f
 mov d0,(28,sp)
 /* Format a53_dcf_path: "C:\DCIM\{dir_num}{dnode+11[0..4]}\{fnode+12..19}.JPG" */
 mov a53_dcf_path,a0
 mov 100,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0
 movbu d0,(8,a0)
 mov d2,d0
 mov 10,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0
 movbu d0,(9,a0)
 add 48,d2
 movbu d2,(10,a0)
 mov a53_dcf_path,a0
 add 11,a0
 add 11,a1
 mov 5,d1                           /* 5-char folder suffix */
4191:
 movbu (a1),d0
 movbu d0,(a0)
 inc a1
 inc a0
 add -1,d1
 bne 4191b
 mov a53_dcf_path,a0
 add 17,a0
 mov a2,a1
 add 12,a1
 mov 8,d1                           /* 8-char stock DCF stem (e.g. P3000194 / PC020194) */
4192:
 movbu (a1),d0
 movbu d0,(a0)
 inc a1
 inc a0
 add -1,d1
 bne 4192b
 movhu (38,a2),d3
 mov d3,(a53_dcf_seq+0x40000000)
 mov 1,d0
 mov d0,(32,sp)                     /* inc_mode = 1 */
 bra 4225f
4195:
 mov 0x12000000,d0
 mov d0,(36,sp)                     /* tag null fnode/dnode -> fallback */

42:
 /* Fallback path: format live 3-digit dir_num into a53_dcf_path[8..10] & [18..20] */
 mov a53_dcf_path,a1
 mov (28,sp),d0
 mov 100,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0
 movbu d0,(8,a1); movbu d0,(18,a1)
 mov d2,d0
 mov 10,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0
 movbu d0,(9,a1); movbu d0,(19,a1)
 add 48,d2
 movbu d2,(10,a1); movbu d2,(20,a1)
 /* 2. Find strictly free slot > d3 (NEVER overwrite any existing photo!) */
 inc d3
 cmp 9999,d3
 bls 421f
 mov 9999,d3
421:
 /* Format 4 decimal digits of d3 into a53_dcf_path[21..24] */
 mov a53_dcf_path,a1
 mov d3,d0
 mov 1000,d1
 ext d0
 div d1,d0
 mov mdr,d2
 add 48,d0
 movbu d0,(21,a1)
 mov d2,d0
 mov 100,d1
 ext d0
 div d1,d0
 mov mdr,d2
 add 48,d0
 movbu d0,(22,a1)
 mov d2,d0
 mov 10,d1
 ext d0
 div d1,d0
 mov mdr,d2
 add 48,d0
 movbu d0,(23,a1)
 add 48,d2
 movbu d2,(24,a1)
 /* Check if slot already exists; if so and d3 < 9999, advance to next slot */
 mov a53_dcf_path,a0
 mov gd_mode,a1                     /* "r" */
 call fopen,[],4
 cmp 0,a0
 beq 422f
 call fclose,[d2,a2,a3],16
 cmp 9999,d3
 bcs 42b

422:
 mov d3,(a53_dcf_seq+0x40000000)
4225:
 /* Record t_recnum = (12,sp) - USCLK */
 mov (12,sp),d0
 mov (USCLK),d1
 mov d1,(40,sp)                     /* step timer start */
 sub d1,d0
 and 0x7fffffff,d0
 mov d0,(a53_dcf_prof+0x40000000)
 /* 3. Direct-DMA fopen("wd") with CACHED Pool-3 ptr (0x6e... + A53_JPG_OFF):
  *    A53 already cleaned D-cache (DC CVAC) & MN already ran FLUSH -> 100% coherent + full burst/DMA speed!
  *    Falls back cleanly to standard fopen("w") if "wd" ever fails. */
 mov a53_dcf_path,a0
 mov a53_mwd,a1
 call fopen,[],4
 cmp 0,a0
 bne 423f
 mov a53_dcf_path,a0
 mov lg_mw,a1
 call fopen,[],4
 cmp 0,a0
 beq 44f
423:
 mov a0,a2                          /* FILE* */
 mov (100,a3),a0                    /* UNCACHED pool3_raw (0xae...): 100% bit-exact zero MN cache hazard! */
 add A53_JPG_OFF,a0                 /* pool3_raw + 0x02000000 */
 mov 1,d0
 mov (24,sp),d1                     /* jpg_len bytes */
 mov a2,a1
 call fwrite,[d2,d3,a2,a3],24
 mov d0,(124,a3)                    /* diag.jpg_written */
 /* Record t_fwrite = (40,sp) - USCLK */
 mov (40,sp),d0
 mov (USCLK),d1
 mov d1,(40,sp)
 sub d1,d0
 and 0x7fffffff,d0
 mov d0,(a53_dcf_prof+0x40000004)
 /* 4. Register in live OM-3 PlayDB: native incremental RECNODE + dcf_regist_file (< 2ms!) */
 mov 98,d0
 mov d0,(A53_PROG)
 mov (32,sp),d0                     /* inc_mode == 1? */
 cmp 1,d0
 bne 430f
 /* 4A. Set fnode->type = 1 (JPEG) and call dcfnum_exec(cmd=2, DCFNUM_RECNODE) */
 mov a53_dcf_req,a0
 mov (24,a0),a1                     /* allocated fnode* */
 mov 1,d0
 movbu d0,(88,a1)                   /* fnode+88 = 1 (JPEG) */
 mov 2,d0
 movhu d0,(0,a0)                    /* req.cmd = DCFNUM_RECNODE (2) */
 call dcfnum_exec,[d2,d3,a2,a3],36
 exthu d0
 mov d0,d2
 /* Record t_recnode = (40,sp) - USCLK */
 mov (40,sp),d0
 mov (USCLK),d1
 mov d1,(40,sp)
 sub d1,d0
 and 0x7fffffff,d0
 mov d0,(a53_dcf_prof+0x40000008)
 cmp 0,d2
 beq 428f
 mov d2,d0
 and 0xff,d0
 asl 8,d0
 or 0x13000000,d0
 mov d0,(36,sp)                     /* tag RECNODE error -> fclose + fallback mount */
 bra 430f
428:
 /* 4B. Register open FILE* metadata (FAT cluster + size + ext) via dcf_regist_file(fp) */
 mov a2,a0
 call dcf_regist_file,[d2,a2,a3],16
 mov d0,d2                          /* save return code across fclose */
 mov a2,a0
 call fclose,[d2,a2,a3],16
 /* Record t_regist_close = (40,sp) - USCLK */
 mov (40,sp),d0
 mov (USCLK),d1
 sub d1,d0
 and 0x7fffffff,d0
 mov d0,(a53_dcf_prof+0x4000000c)
 cmp 0,d2
 bne 429f
 mov 0x10000000,d0                  /* 0x10000000 = pure native incremental DCF OK! */
 mov d0,(a53_dcf_ret+0x40000000)
 bra 435f
429:
 mov d2,d0
 and 0xff,d0
 asl 8,d0
 or 0x14000000,d0
 mov d0,(36,sp)                     /* tag dcf_regist_file error -> fallback mount */
 bra 4305f

430:
 mov a2,a0
 call fclose,[d2,a2,a3],16
4305:
 /* Fallback: full-card PlayDB refresh via dcfnum_exec(cmd=0, media=0) */
 mov a53_dcf_req,a0
 clr d0
 mov 16,d1
431:
 mov d0,(0,a0)
 add 4,a0
 add -1,d1
 bne 431b
 mov a53_dcf_req,a0
 call dcfnum_exec,[d2,d3,a2,a3],36
 exthu d0
 and 0xff,d0
 mov (36,sp),d1
 or d1,d0
 mov d0,(a53_dcf_ret+0x40000000)
435:
 mov (12,sp),d0
 mov (USCLK),d1
 sub d1,d0
 and 0x7fffffff,d0
 mov d0,(116,a3)                    /* diag.us_jpg_save */
 mov (20,sp),a0
 call a53_time_saved,[],0           /* require a complete write and an acknowledged slot */

44:
 /* Wait for silky 30fps optical enlarger curtain sweep (A53_SWEEP >= 16, ~0.5s)
  * then hold 100% spotless print for 0.7s before restoring Live View! */
 mov (A53_PREV_STAGE),d0
 cmp 2,d0
 bne 441f
 mov 100,d0
 mov d0,(A53_PROG)
 mov 60,d2                          /* up to 1.2s cap so sweep NEVER stalls if panel is off */
440:
 mov (A53_SWEEP),d0
 cmp 16,d0
 bcc 442f
 mov 20,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 add -1,d2
 bne 440b
 /* If the panel stopped during the reveal, resume on the still. */
 mov 16,d0
 mov d0,(A53_SWEEP)
442:
 mov 700,d0
 call sdl_dly_tsk,[d2,a2,a3],16
441:
 mov 2,d0                          /* keep sdk_darkroom_busy true after PROG clears */
 mov d0,(a53_job_ready+0x40000000)
 call a53_screen_retire,[d2,d3],12
 mov 80,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 mov (100,a3),d0
 mov d0,(A53_DEFERRED)

 /* Phase 5: Keep Cortex-A53 WARM across consecutive Film & Shift shots (zero reboot/unpack delay!) */
 clr d0
 mov d0,(60,a3)

a53_drain:
 /* A stopped histogram can leave a latched frame. Retry from lg_wk
  * without blocking it or rearming capture while DMA still owns RAW. */
 mov (A53_DEFERRED),d2
 cmp 0,d2
 beq .Ldrained
 mov d2,d0
 cmp 0x80000000,d0
 bcc 1f
 add 0x40000000,d0
1:
 call a53_hd_busy,[d2],8
 cmp 0,d0
 bne 99f
 mov 1,d0
 mov d0,(4,sp)
 mov 1454,d0
 mov d0,(8,sp)
 mov d2,d0
 mov 2,d1
 mov a53_pool_name,a0
 mov 3,a1
 call s2_pool_free,[d2,d3,a2,a3],36
 clr d0
 mov d0,(A53_DEFERRED)
.Ldrained:
 /* Only lg_wk writes the DCF path / diag / report. Snapshot the timing
  * registers before rearming. Another RAW may arrive during metadata I/O. */
 mov A53_DIAG_UC,a3                 /* also on a deferred retry, in a fresh frame */
 call a53_rearm,[d2,d3,a2,a3],24   /* d0 elapsed us (-1 absent), d1 EXIF update OK */
 mov d0,(12,sp)
 mov d1,(16,sp)

 /* Phase 6A: Save 128-byte A53BENCH.BIN */
 mov a53_bin_path,a0
 mov lg_mw,a1
 call fopen,[],4
 cmp 0,a0
 beq 50f
 mov a0,a2
 mov A53_DIAG_UC,a0
 mov 1,d0
 mov 128,d1
 mov a2,a1
 call fwrite,[d2,d3,a2,a3],24
 mov a2,a0
 call fclose,[d2,a2,a3],16

50:
 /* Phase 6B: Save human-readable A53BENCH.TXT (MN header + full A53 report) */
 mov A53_TXT_UC,a1
 mov a53_s_hdr,a0
 call a53_put_str,[],0
 mov (44,a3),d0                     /* us_dma */
 call a53_put_u32,[d2,d3],24
 mov a53_s_boot,a0
 call a53_put_str,[],0
 mov (16,a3),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_prep,a0
 call a53_put_str,[],0
 mov (12,a3),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_ipc,a0
 call a53_put_str,[],0
 mov (36,a3),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_cust,a0
 call a53_put_str,[],0
 mov (52,a3),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_jsav,a0
 call a53_put_str,[],0
 mov (116,a3),d0                    /* us_jpg_save */
 call a53_put_u32,[d2,d3],24
 mov a53_s_elapsed,a0
 call a53_put_str,[],0
 mov (12,sp),d0
 cmp -1,d0
 beq .Ls2_unavailable
 call a53_put_u32,[d2,d3],24
 bra .Ls2_status
.Ls2_unavailable:
 mov a53_s_na,a0
 call a53_put_str,[],0
.Ls2_status:
 mov a53_s_exif,a0
 call a53_put_str,[],0
 mov (16,sp),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_off,a0
 call a53_put_str,[],0
 mov (60,a3),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_p3,a0
 call a53_put_str,[],0
 mov (100,a3),d0
 call a53_put_hex8,[d2,d3],16
 mov a53_s_wb,a0
 call a53_put_str,[],0
 mov (104,a3),d0
 call a53_put_hex8,[d2,d3],16
 mov a53_s_jlen,a0
 call a53_put_str,[],0
 mov (108,a3),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_cvac,a0
 call a53_put_str,[],0
 mov (120,a3),d0
 call a53_put_hex8,[d2,d3],16
 mov a53_s_dcf,a0
 call a53_put_str,[],0
 mov a53_dcf_path,a0
 call a53_put_str,[],0
 mov a53_s_dlast,a0
 call a53_put_str,[],0
 mov (a53_dcf_last+0x40000000),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_dret,a0
 call a53_put_str,[],0
 mov (a53_dcf_ret+0x40000000),d0
 call a53_put_hex8,[d2,d3],16
 mov a53_s_dprof,a0
 call a53_put_str,[],0
 mov (a53_dcf_prof+0x40000000),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_sl,a0
 call a53_put_str,[],0
 mov (a53_dcf_prof+0x40000004),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_sl,a0
 call a53_put_str,[],0
 mov (a53_dcf_prof+0x40000008),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_sl,a0
 call a53_put_str,[],0
 mov (a53_dcf_prof+0x4000000c),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_pdbg,a0
 call a53_put_str,[],0
 mov (a53_phf_dbg+0x40000000),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_psl,a0
 call a53_put_str,[],0
 mov (a53_phf_dbg+0x40000004),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_prd,a0
 call a53_put_str,[],0
 mov (a53_phf_dbg+0x40000008),d0
 call a53_put_u32,[d2,d3],24
 mov a53_s_pcrc,a0
 call a53_put_str,[],0
 mov (a53_phf_dbg+0x4000000c),d0
 call a53_put_hex8,[d2,d3],16
 mov a53_s_pexp,a0
 call a53_put_str,[],0
 mov (a53_phf_dbg+0x40000010),d0
 call a53_put_hex8,[d2,d3],16
 mov a53_s_nl,a0
 call a53_put_str,[],0

 mov a1,d2
 mov A53_TXT_UC,a0
 sub a0,d2

 mov a53_txt_path,a0
 mov lg_mw,a1
 call fopen,[],4
 cmp 0,a0
 beq 98f
 mov a0,a2
 mov A53_TXT_UC,a0
 mov 1,d0
 mov d2,d1
 mov a2,a1
 call fwrite,[d2,d3,a2,a3],24

 mov (76,a3),d2
 cmp 0,d2
 beq 55f
 /* a53_rep_buf was written via uncached A53_REP_UC and never cached by CPU 0 -> DMA-safe! */
 call FLUSH,[d2,d3],16
 mov a53_rep_buf,a0
 mov 1,d0
 mov d2,d1
 mov a2,a1
 call fwrite,[d2,d3,a2,a3],24
55:
 mov a2,a0
 call fclose,[d2,a2,a3],16

98:
99:
 ret [d2,d3,a2,a3],64

/* Only accept an acknowledged pair in the current Pool-3 allocation.
 * No display address is supplied by the external renderer. */
a53_hd_publish:
 clr d1
 mov (152,a0),d0
 cmp 0x48444f4b,d0
 beq 2f
 cmp 0x53574f4b,d0                  /* both panels and all sweep steps flushed */
 bne 1f
 mov 1,d1
2:
 mov a0,d0
 sub A53_CTRL_OFF,d0
 cmp 0xa0000000,d0
 bcs 1f
 cmp 0xb8000000-A53_HD_SIZE,d0
 bhi 1f
 btst 127,d0
 bne 1f
 mov d1,(A53_HD_SEQ)
 mov d0,(A53_HD_BASE)
1:
 ret [],0

a53_hd_busy:
 /* Check pending and latched addresses across the entire retired pool,
  * including a mid-sweep panel switch. Skip stopped channel latches. */
 lsr 4,d0
 mov 0x9bb88000,a0
 mov 0x9bb90000,a1
 .macro A53_DMA_CHECK off
 mov (0x60+\off,a0),d1
 btst 16,d1
 beq .Ldr_dma_next\@
 mov (0x394+\off,a0),d2
 sub d0,d2
 cmp A53_HD_SIZE/16,d2
 bcs .Ldr_dma_busy
.Ldr_dma_next\@:
 .endm
.Ldr_dma_panel:
 mov (0x60,a0),d1
 cmp 0,d1
 beq .Ldr_dma_step
 A53_DMA_CHECK 0
 A53_DMA_CHECK 0x2000
.Ldr_dma_step:
 cmp a1,a0
 beq .Ldr_dma_free
 mov a1,a0
 bra .Ldr_dma_panel
.Ldr_dma_busy:
 mov 1,d0
 ret [d2],8
.Ldr_dma_free:
 clr d0
 ret [d2],8

/* Cancel in-flight publications under the same lock as fs_tick and
 * the GUI handoff. Keep the alias valid until overlay_native restores
 * even a partially disabled IMG2 descriptor. */
a53_screen_retire:
 clr d0
 call LOCK,[d2],8
 mov d0,d2
 clr d0
 mov d0,(A53_PREV_PTR)
 mov d0,(A53_PROG)
 mov d0,(A53_EVF_PAGE)
 mov d0,(CC_REVIEW)
 mov (FS_EPOCH),d0
 inc d0
 mov d0,(FS_EPOCH)
 mov (A53_HD_BASE),d3
 cmp 0,d3
 beq 3f
 lsr 4,d3
 mov (FS_OWNER+68),d0
 sub d3,d0
 cmp A53_HD_SIZE/16,d0
 bcc 2f
 call fs_release,[d2,d3,a2,a3],20
2:
 clr d0
 mov d0,(A53_HD_BASE)
 mov d0,(A53_HD_SEQ)
3:
 mov d2,d0
 call UNLOCK,[d2],8
 ret [d2,d3],12

/* ----------------------------------------------------------------------------
 * a53_build_raw_prev: `call a53_build_raw_prev,[d2,d3,a2,a3],56`
 *   a0 = pool3_cached (BAYER12 3912x8576), a1 = dst YC422 (320x240 = 153,600 B),
 *   d0 = wbR_q8, d1 = wbB_q8.
 * Subsamples real captured BAYER12 photo in ~6 ms -> exact spatial brightness/color
 * distribution for the full-screen darkroom developing animation!
 * Locals (56 B): (4) wbR, (8) wbB, (12) r0_ptr, (16) dst_ptr, (20) py, (24) px,
 *   (28) Y0, (32) Cb, (36) Cr.
 * ---------------------------------------------------------------------------- */
a53_build_raw_prev:
 cmp 128,d0
 bcs 1f
 cmp 1536,d0
 bls 2f
1:
 mov 512,d0
2:
 mov d0,(4,sp)                      /* wbR_q8 */
 cmp 128,d1
 bcs 3f
 cmp 1536,d1
 bls 4f
3:
 mov 512,d1
4:
 mov d1,(8,sp)                      /* wbB_q8 */
 add 12 * A53_RAW_STRIDE,a0         /* start at active row 12 (even -> RGGB) */
 mov a0,(12,sp)                     /* r0_ptr */
 mov a1,(16,sp)                     /* dst_ptr */
 clr d0
 mov d0,(20,sp)                     /* py = 0 */

.Lpr_y:
 mov (20,sp),d0
 cmp 240,d0
 bcc .Lpr_done
 clr d0
 mov d0,(24,sp)                     /* px = 0..159 (160 YC422 pairs = 320 px) */

.Lpr_x:
 mov (24,sp),d0
 cmp 160,d0
 bcc .Lpr_ynext
 /* --- Pixel 0 (x = 2*px): grp = ((2*px) * 13) >> 3, off = grp << 4 --- */
 add d0,d0                          /* 2*px */
 mov 13,d1
 mulu d1,d0
 lsr 3,d0
 asl 4,d0                           /* byte offset inside BAYER12 row */
 mov (12,sp),a2
 add d0,a2                          /* p0 */
 mov a2,a3
 add A53_RAW_STRIDE,a3              /* p1 */
 /* Unpack R, Gr, B at byte 0 of 16-byte group */
 movbu (0,a2),d0
 movbu (1,a2),d2
 mov d2,d1
 and 15,d1
 asl 8,d1
 or d1,d0                           /* R */
 add -255,d0
 bge 10f
 clr d0
10:
 mov (4,sp),d1
 mulu d1,d0
 lsr 12,d0                          /* scaled R -> 0..255 */
 cmp 255,d0
 bls 11f
 mov 255,d0
11:
 mov a53_gamma256,a0
 movbu (d0,a0),d3                   /* r8 */

 lsr 4,d2
 movbu (2,a2),d1
 asl 4,d1
 or d1,d2                           /* Gr */
 add -255,d2
 bge 12f
 clr d2
12:
 lsr 4,d2                           /* G -> 0..255 */
 cmp 255,d2
 bls 13f
 mov 255,d2
13:
 movbu (d2,a0),d2                   /* g8 */

 movbu (1,a3),d0
 lsr 4,d0
 movbu (2,a3),d1
 asl 4,d1
 or d1,d0                           /* B */
 add -255,d0
 bge 14f
 clr d0
14:
 mov (8,sp),d1
 mulu d1,d0
 lsr 12,d0
 cmp 255,d0
 bls 15f
 mov 255,d0
15:
 movbu (d0,a0),d1                   /* b8 */

 /* Y0 = (r8 + 2*g8 + b8) >> 2 */
 mov d3,d0
 add d2,d0
 add d2,d0
 add d1,d0
 lsr 2,d0
 mov d0,(28,sp)                     /* Y0 */
 /* Cb = clamp(128 + ((b8 - Y0) >> 1), 16, 240) */
 sub d0,d1                          /* b8 - Y0 */
 asr 1,d1
 add 128,d1
 cmp 16,d1
 bge 16f
 mov 16,d1
16:
 cmp 240,d1
 ble 17f
 mov 240,d1
17:
 mov d1,(32,sp)                     /* Cb */
 /* Cr = clamp(128 + ((r8 - Y0) >> 1), 16, 240) */
 sub d0,d3                          /* r8 - Y0 */
 asr 1,d3
 add 128,d3
 cmp 16,d3
 bge 18f
 mov 16,d3
18:
 cmp 240,d3
 ble 19f
 mov 240,d3
19:
 mov d3,(36,sp)                     /* Cr */

 /* --- Pixel 1 (x = 2*px + 1): compute Y1 only --- */
 mov (24,sp),d0
 add d0,d0
 inc d0
 mov 13,d1
 mulu d1,d0
 lsr 3,d0
 asl 4,d0
 mov (12,sp),a2
 add d0,a2
 mov a2,a3
 add A53_RAW_STRIDE,a3
 movbu (0,a2),d0
 movbu (1,a2),d2
 mov d2,d1
 and 15,d1
 asl 8,d1
 or d1,d0
 add -255,d0
 bge 20f
 clr d0
20:
 mov (4,sp),d1
 mulu d1,d0
 lsr 12,d0
 cmp 255,d0
 bls 21f
 mov 255,d0
21:
 mov a53_gamma256,a0
 movbu (d0,a0),d3                   /* r8 */

 lsr 4,d2
 movbu (2,a2),d1
 asl 4,d1
 or d1,d2
 add -255,d2
 bge 22f
 clr d2
22:
 lsr 4,d2
 cmp 255,d2
 bls 23f
 mov 255,d2
23:
 movbu (d2,a0),d2                   /* g8 */

 movbu (1,a3),d0
 lsr 4,d0
 movbu (2,a3),d1
 asl 4,d1
 or d1,d0
 add -255,d0
 bge 24f
 clr d0
24:
 mov (8,sp),d1
 mulu d1,d0
 lsr 12,d0
 cmp 255,d0
 bls 25f
 mov 255,d0
25:
 movbu (d0,a0),d1                   /* b8 */
 mov d3,d0
 add d2,d0
 add d2,d0
 add d1,d0
 lsr 2,d0                           /* Y1 */

 /* Pack YC422 word: Y0 | (Cb << 8) | (Y1 << 16) | (Cr << 24) */
 asl 16,d0
 mov (28,sp),d1                     /* Y0 */
 or d1,d0
 mov (32,sp),d1                     /* Cb */
 asl 8,d1
 or d1,d0
 mov (36,sp),d1                     /* Cr */
 asl 24,d1
 or d1,d0
 mov (16,sp),a1
 mov d0,(a1)
 inc4 a1
 mov a1,(16,sp)

 mov (24,sp),d0
 inc d0
 mov d0,(24,sp)
 bra .Lpr_x

.Lpr_ynext:
 mov (12,sp),a0
 add 16 * A53_RAW_STRIDE,a0         /* advance 16 BAYER rows (137,216 B) */
 mov a0,(12,sp)
 mov (20,sp),d0
 inc d0
 mov d0,(20,sp)
 bra .Lpr_y

.Lpr_done:
 ret [d2,d3,a2,a3],64

/* ----------------------------------------------------------------------------
 * a53_build_blob_map: `call a53_build_blob_map,[d2,d3,a2,a3],64`, a0 = dst (80x60 = 4,800 B)
 * Seeds an 11x9 coarse random anchor grid from USCLK (unique per photo!) and bilinearly
 * upsamples to an 80x60 signed speed offset map (-115..+115) so some regions stabilize
 * early while slower pockets keep sizzling with live TV snow until near the end!
 * Locals (64 B): (4) dst, (8) y, (12) y0_row, (16) ty, (20) x, (24) c00, (28) c10, (32) c01, (36) c11.
 * ---------------------------------------------------------------------------- */
a53_build_blob_map:
 mov a0,(4,sp)
 /* 1. Fill 11x9 = 99 coarse random signed anchors (-112..+111) seeded from USCLK */
 mov (USCLK),d2
 or 1,d2
 mov a53_coarse,a1
 mov 99,d3
1:
 mov d2,d0
 asl 13,d0
 xor d0,d2
 mov d2,d0
 lsr 17,d0
 xor d0,d2
 mov d2,d0
 asl 5,d0
 xor d0,d2
 mov d2,d0
 and 255,d0
 add -128,d0                        /* -128..+127 */
 mov d0,d1
 asr 3,d1
 sub d1,d0                          /* ~ -112..+111 */
 movbu d0,(a1)
 inc a1
 add -1,d3
 bne 1b

 /* 2. Bilinear upsample 11x9 -> 80x60 (zero divisions: fy = y*34, fx = x*32 in Q8!) */
 clr d0
 mov d0,(8,sp)                      /* y = 0..59 */
.Lbm_y:
 mov (8,sp),d0
 cmp 60,d0
 bcc .Lbm_done
 mov 34,d1
 mulu d1,d0                         /* fy_q8 = y * 34 (max 59*34 = 2006 -> y0=7, y0+1=8) */
 mov d0,d1
 and 255,d1
 mov d1,(16,sp)                     /* ty (0..255) */
 lsr 8,d0                           /* y0 (0..7) */
 mov 11,d1
 mulu d1,d0                         /* y0 * 11 */
 mov a53_coarse,a0
 add d0,a0
 mov a0,(12,sp)                     /* row0 ptr in a53_coarse */

 clr d0
 mov d0,(20,sp)                     /* x = 0..79 */
.Lbm_x:
 mov (20,sp),d0
 cmp 80,d0
 bcc .Lbm_ynext
 asl 5,d0                           /* fx_q8 = x * 32 (exact 10/80 * 256!) */
 mov d0,d2
 and 255,d2                         /* tx (0..255) */
 lsr 8,d0                           /* x0 (0..9) */
 mov (12,sp),a0
 add d0,a0                          /* &coarse[y0*11 + x0] */
 movbu (0,a0),d0; extb d0; mov d0,(24,sp)   /* c00 */
 movbu (1,a0),d1; extb d1                   /* c10 */
 sub d0,d1
 mul d2,d1
 asr 8,d1
 add d0,d1
 mov d1,(28,sp)                             /* top = c00 + ((c10-c00)*tx)>>8 */

 movbu (11,a0),d0; extb d0                  /* c01 */
 movbu (12,a0),d1; extb d1                  /* c11 */
 sub d0,d1
 mul d2,d1
 asr 8,d1
 add d0,d1                                  /* bot */

 mov (28,sp),d0                             /* top */
 sub d0,d1                                  /* bot - top */
 mov (16,sp),d2                             /* ty */
 mul d2,d1
 asr 8,d1
 add d0,d1                                  /* val = top + ((bot-top)*ty)>>8 */
 /* Boost contrast 1.5x (clamp -115..+115) so organic fast/slow pockets are unmistakable! */
 mov d1,d0
 asr 1,d0
 add d0,d1
 cmp -115,d1
 bge 2f
 mov -115,d1
2:
 cmp 115,d1
 ble 3f
 mov 115,d1
3:
 mov (4,sp),a1
 movbu d1,(a1)
 inc a1
 mov a1,(4,sp)
 mov (20,sp),d0
 inc d0
 mov d0,(20,sp)
 bra .Lbm_x

.Lbm_ynext:
 mov (8,sp),d0
 inc d0
 mov d0,(8,sp)
 bra .Lbm_y

.Lbm_done:
 ret [d2,d3,a2,a3],64

/* ----------------------------------------------------------------------------
 * a53_c41_neg_word: `call a53_c41_neg_word,[d2,d3],24`, d0 = positive YC422 word
 * Converts a YC422 pixel pair into authentic Kodak Gold 200 C-41 Orange-Mask Negative:
 *   - Photo shadows (Y=0)   -> translucent Kodak orange mask (Y=166, Cb=82, Cr=172)
 *   - Photo highlights(255) -> dense cool dark negative      (Y=39,  Cb=136, Cr=120)
 *   - Complementary chroma inversion (-3/4) on Cb/Cr!
 * Locals (24 B): (4) W, (8) dy, (12) acc; saved [d2,d3] at (16..23,sp).
 * Preserves d2, d3, a2, a3!
 * ---------------------------------------------------------------------------- */
a53_c41_neg_word:
 mov d0,(4,sp)                      /* W */
 mov d0,d1
 and 255,d1                         /* Y0 */
 lsr 16,d0
 and 255,d0                         /* Y1 */
 mov d1,d2
 add d0,d2
 lsr 1,d2                           /* (Y0 + Y1) >> 1 */
 mov 255,d3
 sub d2,d3
 mov d3,(8,sp)                      /* dy = 255 - avgY (0..255) */

 lsr 1,d1                           /* Y0 >> 1 */
 mov 166,d2
 sub d1,d2                          /* ny0 (39..166) */
 lsr 1,d0                           /* Y1 >> 1 */
 mov 166,d3
 sub d0,d3                          /* ny1 (39..166) */
 asl 16,d3
 or d3,d2
 mov d2,(12,sp)                     /* acc = ny0 | (ny1 << 16) */

 /* ncb = clamp(136 - (((Cb - 128) * 3) >> 2) - ((dy * 54) >> 8), 16, 240) */
 mov (4,sp),d0
 lsr 8,d0
 and 255,d0
 add -128,d0                        /* dCb (signed) */
 mov d0,d1
 add d1,d1
 add d0,d1                          /* dCb * 3 */
 asr 2,d1                           /* (dCb * 3) >> 2 */
 mov 136,d0
 sub d1,d0
 mov (8,sp),d2                      /* dy */
 mov 54,d3
 mulu d3,d2
 lsr 8,d2
 sub d2,d0
 cmp 16,d0
 bge 1f
 mov 16,d0
1:
 cmp 240,d0
 ble 2f
 mov 240,d0
2:
 asl 8,d0
 mov (12,sp),d1
 or d0,d1
 mov d1,(12,sp)

 /* ncr = clamp(120 - (((Cr - 128) * 3) >> 2) + ((dy * 52) >> 8), 16, 240) */
 mov (4,sp),d0
 lsr 24,d0
 add -128,d0                        /* dCr (signed) */
 mov d0,d1
 add d1,d1
 add d0,d1
 asr 2,d1
 mov 120,d0
 sub d1,d0
 mov (8,sp),d2                      /* dy */
 mov 52,d3
 mulu d3,d2
 lsr 8,d2
 add d2,d0
 cmp 16,d0
 bge 3f
 mov 16,d0
3:
 cmp 240,d0
 ble 4f
 mov 240,d0
4:
 asl 24,d0
 mov (12,sp),d1
 or d1,d0
 ret [d2,d3],24

/* ----------------------------------------------------------------------------
 * a53_prog_draw: `call a53_prog_draw,[d2,d3,a2,a3],96`,
 *   a1 = YC422 page buffer (320x240 scaled FULL-SCREEN by IMG2!), d0 = prog (1..100).
 * Mode C: Real C-41 Orange-Mask Negative -> Bleach/Fix -> Optical Enlarger Curtain Sweep!
 *   - Case 0 (A53_PREV_PTR == 0): Dark unexposed C-41 film base + fine live silver grain.
 *   - Case 1 (A53_PREV_STAGE == 2 && A53_SWEEP >= 16): 100% spotless Kodak Gold 200 print.
 *   - Case 2 (A53_PREV_STAGE == 2 && A53_SWEEP < 16): 30fps curved glowing warm-white
 *     optical enlarger curtain sweeping left -> right, optically inverting the crisp C-41
 *     orange negative into the final Kodak Gold 200 positive in real time!
 *   - Case 3 (A53_PREV_STAGE == 1): Uneven organic developer clouds revealing the C-41
 *     orange-mask negative + milky silver-halide bleach/fix clearing + fine live grain!
 * Locals (96 B, (4,sp)..(76,sp); saved [d2,d3,a2,a3] at (80..95,sp)):
 *   (4) page_base, (8) prog, (12) base_dev/slit_x, (16) py, (20) px,
 *   (24) blob_row/row_slit_x, (28) W, (32) lp/inv, (36) ql/qinv, (40) negW,
 *   (56) base_fix/glow, (60) g_shift/d_signed, (64) B_dith, (68) veil, (72) out_acc.
 * ---------------------------------------------------------------------------- */
a53_prog_draw:
 mov a1,(4,sp)                      /* page base */
 cmp 100,d0
 bls 1f
 mov 100,d0
1:
 mov d0,(8,sp)                      /* clamped prog 1..100 */

 /* Advance per-frame counter & build fresh Xorshift32 seed for live film grain */
 mov (A53_FRAME_CNT),d1
 inc d1
 mov d1,(A53_FRAME_CNT)
 mov 0x9e3779b9,d0
 mulu d1,d0
 xor 0x517cc1b7,d0
 cmp 0,d0
 bne 10f
 mov 1,d0
10:
 mov d0,d2                          /* d2 = live per-frame Xorshift32 RNG state */

 /* Check if real photo preview is ready (A53_PREV_PTR != 0) */
 mov (A53_PREV_PTR),a2
 cmp 0,a2
 bne .Ldr_has_prev

 /* Case 0: First ~0.5s -> dark unexposed C-41 film base (Y=18+-8, Cb=116, Cr=138) */
 mov 38400,d3
 mov a1,a3
2:
 mov d2,d0; asl 13,d0; xor d0,d2
 mov d2,d0; lsr 17,d0; xor d0,d2
 mov d2,d0; asl 5,d0;  xor d0,d2
 mov d2,d0
 and 15,d0
 add 11,d0                          /* Y0 = 11..26 */
 mov d2,d1
 lsr 8,d1
 and 15,d1
 add 11,d1                          /* Y1 = 11..26 */
 asl 16,d1
 or d1,d0
 or 0x8a007400,d0                   /* Cb=116 (0x74), Cr=138 (0x8a) */
 mov d0,(a3)
 inc4 a3
 add -1,d3
 bne 2b
 jmp .Ldr_hairline

.Ldr_has_prev:
 mov (A53_PREV_STAGE),d0
 cmp 2,d0
 bne .Ldr_c41_bath

 /* A53_PREV_STAGE == 2: check if optical enlarger curtain has finished (A53_SWEEP >= 16, ~0.5s) */
 mov (A53_SWEEP),d0
 cmp 16,d0
 bcs .Ldr_enlarger_sweep

 /* Case 1: Sweep finished -> 100% rock-steady Kodak Gold 200 positive (no hairline!) */
 mov 38400,d1
 mov a1,a3
3:
 mov (0,a2),d0
 mov d0,(0,a3)
 mov (4,a2),d0
 mov d0,(4,a3)
 mov (8,a2),d0
 mov d0,(8,a3)
 mov (12,a2),d0
 mov d0,(12,a3)
 add 16,a2
 add 16,a3
 add -4,d1
 bne 3b
 jmp .Ldr_ret

/* ---- Case 2: Silky 30fps Curved Optical Enlarger Curtain Sweep (A53_SWEEP 0..15, ~0.5s) ---- */
.Ldr_enlarger_sweep:
 mov d0,d1
 inc d1
 mov d1,(A53_SWEEP)                 /* advance 1 step per frame (~0.5s total at 30fps!) */
 mov d0,d1
 asl 4,d0                           /* sweep * 16 */
 asl 3,d1                           /* sweep * 8 */
 add d1,d0                          /* sweep * 24 */
 add -24,d0                         /* slit_x = sweep * 24 - 24 (-24 .. +336 px) */
 mov d0,(12,sp)

 mov a1,a3                          /* dst YC422 */
 clr d0
 mov d0,(16,sp)                     /* py = 0..239 */

.Lsw_row:
 mov (16,sp),d0
 cmp 240,d0
 bcc .Lsw_done
 /* Gentle curved optical lens arc: curve_x = 12 - (((py - 120)^2) >> 10) */
 add -120,d0
 mul d0,d0
 lsr 10,d0
 mov 12,d1
 sub d0,d1
 mov (12,sp),d0                     /* slit_x */
 add d1,d0
 mov d0,(24,sp)                     /* row_slit_x */

 clr d0
 mov d0,(20,sp)                     /* px = 0..159 */

.Lsw_col:
 mov (20,sp),d0
 cmp 160,d0
 bcc .Lsw_next_row

 mov (a2),d3                        /* positive Kodak Gold 200 word W */
 inc4 a2
 mov d3,(28,sp)

 /* d = row_slit_x - (px << 1) */
 mov d0,d1
 add d1,d1                          /* x = px * 2 */
 mov (24,sp),d0                     /* row_slit_x */
 sub d1,d0                          /* d (signed pixel distance behind slit) */

 /* Fast path LEFT (d >= 24): already optically printed -> 100% pure positive! */
 cmp 24,d0
 blt 1f
 mov d3,d0
 bra .Lsw_store
1:
 /* Fast path RIGHT (d <= -24): crisp C-41 orange-mask negative from PREV1 (ZERO jump!) */
 cmp -24,d0
 bgt 2f
 mov (A53_PREV1_OFF-A53_PREV_OFF-4,a2),d0
 call a53_c41_neg_word,[d2,d3],24
 bra .Lsw_store
2:
 /* Glowing warm-white optical enlarger slit (-23 <= d <= +23): blend PREV1 neg -> PREV2 pos! */
 mov d0,(60,sp)                     /* d */
 mov (A53_PREV1_OFF-A53_PREV_OFF-4,a2),d0
 call a53_c41_neg_word,[d2,d3],24
 mov d0,(40,sp)                     /* negW */

 /* inv = clamp((d + 24) * 5 + ((d + 24) >> 1), 0, 256) */
 mov (60,sp),d0
 add 24,d0                          /* u = 1..47 */
 mov d0,d1
 asl 2,d1
 add d0,d1                          /* u * 5 */
 lsr 1,d0
 add d0,d1                          /* u * 5 + (u >> 1) */
 cmp 256,d1
 bls 3f
 mov 256,d1
3:
 mov d1,(32,sp)                     /* inv */
 mov 256,d0
 sub d1,d0
 mov d0,(36,sp)                     /* qinv = 256 - inv */

 /* glow = (24 - abs(d)) << 2 (4..96 warm-white optical bloom) */
 mov (60,sp),d0
 cmp 0,d0
 bge 4f
 clr d1
 sub d0,d1
 mov d1,d0
4:
 mov 24,d1
 sub d0,d1
 asl 2,d1
 mov d1,(56,sp)                     /* glow */

 /* Y0 = clamp(((posY0 * inv + negY0 * qinv) >> 8) + glow, 0, 255) */
 mov (28,sp),d0
 and 255,d0
 mov (32,sp),d1
 mulu d1,d0
 mov (40,sp),d3
 and 255,d3
 mov (36,sp),d1
 mulu d1,d3
 add d3,d0
 lsr 8,d0
 mov (56,sp),d1                     /* glow */
 add d1,d0
 cmp 255,d0
 bls 5f
 mov 255,d0
5:
 mov d0,(72,sp)                     /* out_acc = Y0 */

 /* Cb = clamp(((posCb * inv + negCb * qinv) >> 8) - (glow >> 3), 16, 240) */
 mov (28,sp),d0
 lsr 8,d0
 and 255,d0
 mov (32,sp),d1
 mulu d1,d0
 mov (40,sp),d3
 lsr 8,d3
 and 255,d3
 mov (36,sp),d1
 mulu d1,d3
 add d3,d0
 lsr 8,d0
 mov (56,sp),d1
 lsr 3,d1
 sub d1,d0
 cmp 16,d0
 bge 6f
 mov 16,d0
6:
 cmp 240,d0
 ble 7f
 mov 240,d0
7:
 asl 8,d0
 mov (72,sp),d1
 or d0,d1
 mov d1,(72,sp)

 /* Y1 = clamp(((posY1 * inv + negY1 * qinv) >> 8) + glow, 0, 255) */
 mov (28,sp),d0
 lsr 16,d0
 and 255,d0
 mov (32,sp),d1
 mulu d1,d0
 mov (40,sp),d3
 lsr 16,d3
 and 255,d3
 mov (36,sp),d1
 mulu d1,d3
 add d3,d0
 lsr 8,d0
 mov (56,sp),d1
 add d1,d0
 cmp 255,d0
 bls 8f
 mov 255,d0
8:
 asl 16,d0
 mov (72,sp),d1
 or d0,d1
 mov d1,(72,sp)

 /* Cr = clamp(((posCr * inv + negCr * qinv) >> 8) + (glow >> 3), 16, 240) */
 mov (28,sp),d0
 lsr 24,d0
 mov (32,sp),d1
 mulu d1,d0
 mov (40,sp),d3
 lsr 24,d3
 mov (36,sp),d1
 mulu d1,d3
 add d3,d0
 lsr 8,d0
 mov (56,sp),d1
 lsr 3,d1
 add d1,d0
 cmp 16,d0
 bge 9f
 mov 16,d0
9:
 cmp 240,d0
 ble 10f
 mov 240,d0
10:
 asl 24,d0
 mov (72,sp),d1
 or d1,d0

.Lsw_store:
 mov d0,(a3)
 inc4 a3
 mov (20,sp),d0
 inc d0
 mov d0,(20,sp)
 jmp .Lsw_col

.Lsw_next_row:
 mov (16,sp),d0
 inc d0
 mov d0,(16,sp)
 jmp .Lsw_row

.Lsw_done:
 jmp .Ldr_ret                       /* ZERO hairline clutter during optical enlarger sweep! */

/* ---- Case 3: C-41 Uneven Orange-Mask Negative Emergence + Bleach/Fix Clearing ---- */
.Ldr_c41_bath:
 add A53_PREV1_OFF-A53_PREV_OFF,a2  /* Stage 1 reads strictly from PREV1 (isolated from A53 PREV2!) */
 /* Smooth 30fps continuous visual progress (Q3 fixed-point, 80..760 = 10%..95%) */
 mov (A53_VIS_PROG),d1
 add 6,d1                           /* +0.75%/frame (+22.5%/sec -> continuous 30fps flow!) */
 mov (8,sp),d0                      /* target A53_PROG (0..100) */
 asl 3,d0                           /* target_q3 */
 sub d1,d0
 cmp 40,d0                          /* lagging > 5% behind real A53 progress? */
 ble 10f
 add 4,d1                           /* gentle catch-up */
10:
 cmp 760,d1
 bls 11f
 mov 760,d1                         /* cap at 95.0% until PRV2 arrives */
11:
 mov d1,(A53_VIS_PROG)
 /* base_dev = ((v_q3 * 7) >> 3) - 150 */
 mov 7,d0
 mulu d1,d0
 lsr 3,d0
 add -150,d0
 mov d0,(12,sp)                     /* base_dev (signed, smooth every frame!) */

 /* base_fix = (((v_q3 - 440) * 9) >> 3) */
 mov d1,d0
 add -440,d0
 mov 9,d3
 mul d3,d0
 asr 3,d0
 mov d0,(56,sp)                     /* base_fix (signed, smooth every frame!) */

 /* g_shift: 4 (<50%), 5 (50..77%), 6 (>=78%) */
 lsr 3,d1
 mov 4,d0
 cmp 50,d1
 bcs 1f
 mov 5,d0
 cmp 78,d1
 bcs 1f
 mov 6,d0
1:
 mov d0,(60,sp)                     /* g_shift */

 mov a1,a3                          /* dst YC422 */
 clr d0
 mov d0,(16,sp)                     /* py = 0..239 */

.Ldr_row:
 mov (16,sp),d0
 cmp 240,d0
 bcc .Ldr_hairline
 lsr 2,d0
 mov 80,d1
 mulu d1,d0
 mov (A53_PREV_PTR),a0
 add A53_BLOB_OFF-A53_PREV_OFF,a0
 add d0,a0
 mov a0,(24,sp)                     /* blob_row (80 signed bytes) */

 clr d0
 mov d0,(20,sp)                     /* px = 0..159 */

.Ldr_col:
 mov (20,sp),d0
 cmp 160,d0
 bcc .Ldr_next_row

 /* Live per-pixel Xorshift32 for fine silver grain + cloud edge dithering */
 mov d2,d0; asl 13,d0; xor d0,d2
 mov d2,d0; lsr 17,d0; xor d0,d2
 mov d2,d0; asl 5,d0;  xor d0,d2

 mov (a2),d3                        /* positive preview word W */
 inc4 a2
 mov d3,(28,sp)

 /* B_dith = (int8)blob_row[px >> 1] + ((d2 & 15) - 8) -> melts 4x4 block edges completely! */
 mov (20,sp),d0
 lsr 1,d0
 mov (24,sp),a0
 movbu (d0,a0),d1
 extb d1
 mov d2,d0
 and 15,d0
 add -8,d0
 add d0,d1
 mov d1,(64,sp)                     /* B_dith (signed) */

 /* lp = base_dev + B_dith */
 mov (12,sp),d0
 add d0,d1                          /* lp (signed) */

 /* Fast path: lp <= 0 -> dark unexposed C-41 film base + fine live grain */
 cmp 0,d1
 bgt 4f
 mov d2,d0
 lsr 8,d0
 extb d0
 mov (60,sp),d1
 asr d1,d0
 add 18,d0
 cmp 0,d0
 bge 41f
 clr d0
41:
 mov d0,d3                          /* Y0 */
 mov d2,d0
 lsr 16,d0
 extb d0
 asr d1,d0
 add 18,d0
 cmp 0,d0
 bge 42f
 clr d0
42:
 asl 16,d0
 or d3,d0
 mov (A53_FILM_CAT),d0
 cmp 1,d0
 beq .Ldr_e6_base
 cmp 2,d0
 beq .Ldr_ecn2_base
 cmp 3,d0
 beq .Ldr_inst_base
 or 0x8a007400,d0                   /* C-41: warm orange mask Cb=116, Cr=138 */
 jmp .Ldr_store
.Ldr_e6_base:
 or 0x74009400,d0                   /* E-6 Slide: cool 5000K reversal bath Cb=148, Cr=116 */
 jmp .Ldr_store
.Ldr_ecn2_base:
 or 0x72009000,d0                   /* ECN-2 Cinema: dark carbon remjet bath Cb=144, Cr=114 */
 jmp .Ldr_store
.Ldr_inst_base:
 or 0x80008000,d0                   /* Instant: neutral opalescent base Cb=128, Cr=128 */
 jmp .Ldr_store

4:
 cmp 256,d1
 ble 43f
 mov 256,d1
43:
 mov d1,(32,sp)                     /* lp (1..256) */
 mov 256,d0
 sub d1,d0
 mov d0,(36,sp)                     /* ql = 256 - lp */

 /* fix_clear = clamp(base_fix + B_dith, 0, 256); veil = (lp * (256 - fix_clear)) >> 10 */
 mov (56,sp),d0                     /* base_fix */
 mov (64,sp),d3                     /* B_dith */
 add d3,d0
 cmp 0,d0
 bge 44f
 clr d0
44:
 cmp 256,d0
 ble 45f
 mov 256,d0
45:
 mov 256,d3
 sub d0,d3                          /* 256 - fix_clear */
 mulu d1,d3                         /* lp * (256 - fix_clear) */
 lsr 10,d3                          /* veil (0..64) */
 mov d3,(68,sp)

 /* C-41 & ECN-2: negative emergence; E-6 Slide & Instant: positive reversal/emergence! */
 mov (28,sp),d0
 mov (A53_FILM_CAT),d1
 cmp 1,d1
 beq 46f
 cmp 3,d1
 beq 46f
 call a53_c41_neg_word,[d2,d3],24
46:
 mov d0,(40,sp)                     /* target bath word */

 /* Y0: base(18) -> negY0 by lp, then milky veil(162) by veil, then +grain */
 and 255,d0                         /* ny0 */
 mov (32,sp),d1                     /* lp */
 mulu d1,d0
 mov (36,sp),d3                     /* ql */
 mov 18,d1
 mulu d1,d3
 add d3,d0
 lsr 8,d0                           /* v */
 mov (68,sp),d1                     /* veil */
 cmp 0,d1
 beq 51f
 mov 256,d3
 sub d1,d3                          /* qv */
 mulu d3,d0
 mov 162,d3
 mulu d1,d3
 add d3,d0
 lsr 8,d0
51:
 mov d2,d3
 lsr 8,d3
 extb d3
 mov (60,sp),d1
 asr d1,d3
 add d3,d0
 cmp 0,d0
 bge 52f
 clr d0
52:
 cmp 255,d0
 ble 53f
 mov 255,d0
53:
 mov d0,(72,sp)                     /* out_acc = Y0 */

 /* Cb: base(116) -> negCb by lp, then milky veil(116) by veil */
 mov (40,sp),d0
 lsr 8,d0
 and 255,d0                         /* ncb */
 mov (32,sp),d1
 mulu d1,d0
 mov (36,sp),d3
 mov 116,d1
 mulu d1,d3
 add d3,d0
 lsr 8,d0
 mov (68,sp),d1
 cmp 0,d1
 beq 54f
 mov 256,d3
 sub d1,d3
 mulu d3,d0
 mov 116,d3
 mulu d1,d3
 add d3,d0
 lsr 8,d0
54:
 asl 8,d0
 mov (72,sp),d3
 or d0,d3
 mov d3,(72,sp)

 /* Y1: base(18) -> negY1 by lp, then milky veil(162) by veil, then +grain */
 mov (40,sp),d0
 lsr 16,d0
 and 255,d0                         /* ny1 */
 mov (32,sp),d1
 mulu d1,d0
 mov (36,sp),d3
 mov 18,d1
 mulu d1,d3
 add d3,d0
 lsr 8,d0
 mov (68,sp),d1
 cmp 0,d1
 beq 55f
 mov 256,d3
 sub d1,d3
 mulu d3,d0
 mov 162,d3
 mulu d1,d3
 add d3,d0
 lsr 8,d0
55:
 mov d2,d3
 lsr 16,d3
 extb d3
 mov (60,sp),d1
 asr d1,d3
 add d3,d0
 cmp 0,d0
 bge 56f
 clr d0
56:
 cmp 255,d0
 ble 57f
 mov 255,d0
57:
 asl 16,d0
 mov (72,sp),d3
 or d0,d3
 mov d3,(72,sp)

 /* Cr: base(138) -> negCr by lp, then milky veil(138) by veil */
 mov (40,sp),d0
 lsr 24,d0                          /* ncr */
 mov (32,sp),d1
 mulu d1,d0
 mov (36,sp),d3
 mov 138,d1
 mulu d1,d3
 add d3,d0
 lsr 8,d0
 mov (68,sp),d1
 cmp 0,d1
 beq 58f
 mov 256,d3
 sub d1,d3
 mulu d3,d0
 mov 138,d3
 mulu d1,d3
 add d3,d0
 lsr 8,d0
58:
 asl 24,d0
 mov (72,sp),d3
 or d3,d0

.Ldr_store:
 mov d0,(a3)
 inc4 a3
 mov (20,sp),d0
 inc d0
 mov d0,(20,sp)
 jmp .Ldr_col

.Ldr_next_row:
 mov (16,sp),d0
 inc d0
 mov d0,(16,sp)
 jmp .Ldr_row

.Ldr_hairline:
.Ldr_ret:
 ret [d2,d3,a2,a3],96

/* 256-entry sRGB gamma table (round(255*(i/255)^(1/2.2))) for instant BAYER12 darkroom preview */
a53_gamma256:
 .byte   0, 21, 28, 34, 39, 43, 47, 50, 54, 57, 59, 62, 65, 67, 70, 72
 .byte  74, 76, 78, 80, 82, 84, 86, 88, 89, 91, 93, 94, 96, 98, 99,101
 .byte 102,104,105,107,108,109,111,112,113,115,116,117,118,120,121,122
 .byte 123,124,126,127,128,129,130,131,132,133,134,135,137,138,139,140
 .byte 141,142,143,144,145,146,147,148,149,150,150,151,152,153,154,155
 .byte 156,157,158,159,160,160,161,162,163,164,165,166,166,167,168,169
 .byte 170,170,171,172,173,174,174,175,176,177,178,178,179,180,181,181
 .byte 182,183,184,184,185,186,186,187,188,189,189,190,191,191,192,193
 .byte 193,194,195,195,196,197,197,198,199,199,200,201,201,202,203,203
 .byte 204,205,205,206,206,207,208,208,209,210,210,211,211,212,213,213
 .byte 214,214,215,216,216,217,217,218,219,219,220,220,221,221,222,223
 .byte 223,224,224,225,225,226,226,227,228,228,229,229,230,230,231,231
 .byte 232,232,233,234,234,235,235,236,236,237,237,238,238,239,239,240
 .byte 240,241,241,242,242,243,243,244,244,245,245,246,246,247,247,248
 .byte 248,249,249,250,250,251,251,252,252,253,253,254,254,255,255,255
 .byte 255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255

/* ----------------------------------------------------------------------------
 * Static strings & compact buffers (.ext13 — 18 KB SMALLER than Round 4!)
 * ---------------------------------------------------------------------------- */
a53_done:      .byte 0
 .balign 4
a53_edge:      .long 0
a53_prog:      .long 0
a53_evf_page:  .long 0
a53_hd_base:   .long 0
a53_hd_seq:    .long 0
a53_deferred:  .long 0
a53_prev_ptr:  .long 0
a53_prev_stage:.long 0
a53_frame_cnt: .long 0
a53_no_rv:     .long 0
a53_sweep:     .long 0
a53_vis_prog:  .long 80
a53_film_cat:  .long 0
a53_coarse:    .space 100
a53_dcf_seq:   .long 9000
a53_dcf_last:  .long 0
a53_dcf_ret:   .long 0
a53_dcf_req:   .space 64
a53_armed:     .long 0
a53_film_loaded:.long 0
a53_pw_state:  .long 0
a53_pw_cnt:    .long 0
a53_boot_dat:  .long 0              /* 0 unchecked, 1 present, 2 missing, 3 wake attempted */
a53_multi_mode:.long 0
a53_cap_slot:  .long -1
a53_job_ready: .long 0              /* 0 idle or rendering under PROG, 1 queued, 2 draining */
a53_bg_delay:  .long 0
a53_cap_raw:   .long 0
a53_dma_us:    .long 0
a53_dat_uc:    .long 0
a53_cmd_buf:   .long 0
a53_hex_tbl:   .ascii "0123456789abcdef"
a53_pool_name: .asciz "a53raw"
a53_mwd:       .asciz "wd"
a53_trig_path: .asciz "C:\\OM3MOD\\A53TEST.TXT"
a53_uu_path:   .asciz "C:\\OM3MOD\\A53BENCH.DAT"
a53_phf_path:  .asciz "C:\\OM3MOD\\P00.PHF"
a53_bin_path:  .asciz "C:\\OM3MOD\\A53BENCH.BIN"
a53_txt_path:  .asciz "C:\\OM3MOD\\A53BENCH.TXT"
a53_dcf_path:  .asciz "C:\\DCIM\\299OMSYS\\P2999001.JPG"
a53_hdr_echo:  .asciz ":cc echo -n '"
a53_ftr_first: .asciz "' >/tmp/b.s"
a53_ftr_app:   .asciz "' >>/tmp/b.s"
a53_exec_pre:  .asciz ":cc rm -rf /tmp/r4 && mkdir /tmp/r4 && tr jkvw '\\045\\047\\012\\134' </tmp/b.s >/tmp/b.uu && uudecode /tmp/b.uu && zcat /tmp/b.gz | tar -xf - -C /tmp/r4 && /tmp/r4/a53raw64 "
a53_exec_warm: .asciz ":cc /tmp/r4/a53raw64 "
a53_exec_post: .asciz " 02c00000 >/tmp/rep64.txt 2>&1; /tmp/r4/a53send /tmp/rep64.txt"
a53_s_hdr:     .asciz "=== OM-3 REAL-SHUTTER 64-BIT PLAN-B RAW->20MP JPEG (v5) ===\nRAW_DMA_33MB_US="
a53_s_boot:    .asciz "\nA53_COMPUTE_BOOT_US="
a53_s_prep:    .asciz "\nMN_PREP_US="
a53_s_ipc:     .asciz "\nA53_IPC_10X_PING_US="
a53_s_cust:    .asciz "\nA53_PLANB_ALL_US="
a53_s_jsav:    .asciz "\nSD_JPG_WRITE_US="
a53_s_off:     .asciz "\nA53_POWER_OFF_US="
a53_s_p3:      .asciz "\nMN_POOL3_RAW=0x"
a53_s_wb:      .asciz "\nMN_POOL3_WB_MAGIC=0x"
a53_s_jlen:    .asciz "\nMN_POOL3_JPG_LEN="
a53_s_cvac:    .asciz "\nMN_POOL3_CVAC=0x"
a53_s_dcf:     .asciz "\nDCF_PATH="
a53_s_dlast:   .asciz "\nDCF_LAST_NUM="
a53_s_dret:    .asciz "\nDCF_REGIST_RET=0x"
a53_s_dprof:   .asciz "\nDCF_US="
a53_s_sl:      .asciz "/"
a53_s_pdbg:    .asciz "\nPHF_DBG=st:"
a53_s_psl:     .asciz " slot:"
a53_s_prd:     .asciz " rd:"
a53_s_pcrc:    .asciz " crc:0x"
a53_s_pexp:    .asciz " exp:0x"
a53_s_nl:      .asciz "\n\n"
 .balign 4
a53_phf_dbg:   .space 20
a53_dcf_prof:  .space 16
 .balign 64
a53_diag:      .space 128
 .balign 64
a53_mn_lut:    .space 256
 .balign 64
a53_rep_buf:   .space 512
 .include "a53_time.inc"
 .ifdef OM3_AIRDROP

.include "airdrop_mn.inc"
 .endif

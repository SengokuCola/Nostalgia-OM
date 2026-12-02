/* ------------------------------------------------------------------ PHYS.BIN + 12-bit Positive Hardware ISP + Continuous Chroma Coupling + 3-Ch C/M/Y Grain (v0.2.1-h5)
 * Reads C:\OM3MOD\PHYS.BIN (1,312 B, magic 'OM3F', v1, CRC-32 bound to LOOKS.BIN) at the first half-press
 * and lazily loads C:\OM3MOD\P{00..19}.Y33 (18,368 B, v5 "OM4H") into static CACHED RAM (`ph_work_buf` in .ext13).
 *
 * P{jj}.Y33 v5 layout (18,368 B — 100% fits in L1/L2 cache, ZERO 3D LUT, ZERO color banding!):
 *   +0..63         64 B header:
 *                    +0..17  hw_mat[9] i16 (row-sum 256 emulsion layerMat -> TruePic X hardware 3x3 in colourmix.inc)
 *                    +18..19 grain_q10 u16 (1:1 physical grain amplitude; 0 = grain off)
 *                    +20..23 magic = 0x48344d4f ("OM4H")
 *                    +24..35 res_coeffs[6] i16 Q8: [a01, a02, a11, a12, a21, a22] (neutral-preserving chroma coupling)
 *                    +36..39 cb0, cr0 i16 (neutral chroma center [0..255])
 *   +64..1983      1,920 B = 3 x (256 main + 64 fine) u16 12-bit FULL-CHAIN POSITIVE Gamma curves
 *                    -> copied directly into TruePic X hardware RGB Gamma tables O+1252/1892/2532 (0 ms CPU!)
 *   +1984..18367   16,384 B = 64 x 64 x 4 B seamless toroidal 3-channel C/M/Y chromatic dye-cloud grain tile
 *                    (byte 0 = gY, byte 1 = gCb, byte 2 = gCr, all i8 Q5)
 *
 * Post-develop execution (phys_run):
 *   1-row in-place hl_open (splits seamlessly across any 128 MB bus window edge!) -> continuous 6-multiply
 *   neutral-preserving YCbCr chroma coupling (ZERO quantization, ZERO banding!) + 3-ch C/M/Y chromatic grain.
 */
.section .ext13,"ax"

 .set PH_MAGIC,      0x46334d4f     /* "OM3F" (PHYS.BIN) */
 .set PH_MAGIC_V4,   0x48344d4f     /* "OM4H" (Hardware-ISP bundle magic) */
 .set PH_LEN,        1312           /* 32 + 20 * 64 */
 .set PH_Y33_LEN,    20416          /* 64 + 1920 + 16384 + 2048 */
 .set PH_GAMMA_OFF,  64
 .set PH_TILE_OFF,   1984
 .set PH_CBTAB_OFF,  18368          /* 256 x 4 B L1-cached Cb coupling table */
 .set PH_CRTAB_OFF,  19392          /* 256 x 4 B L1-cached Cr coupling table */

/* ph_valid: `call ph_valid,[d2,d3,a2,a3],20`, a0 = 1312-byte buffer -> d0 = 1 if valid, else 0. */
ph_valid:
 mov a0,a2
 mov (a2),d0
 cmp PH_MAGIC,d0
 bne 8f
 mov (4,a2),d0                      /* u16 1 | u16 1312 (0x0520) */
 cmp 0x05200001,d0
 bne 8f
 movhu (12,a2),d0
 cmp 20,d0
 bne 8f
 mov -1,d0
 mov a2,a0
 add 12,a0
 mov PH_LEN - 12,d1
 call sd_crc,[d2,d3],12
 not d0
 mov (8,a2),d1
 cmp d1,d0
 bne 8f
 mov 1,d0
 ret [d2,d3,a2,a3],20
8:
 clr d0
 ret [d2,d3,a2,a3],20

/* ph_alloc_y33: `call ph_alloc_y33,[d2,d3,a2,a3],32` -> d0 = CPU pointer to 18,368 B CACHED .ext13 buffer. */
ph_alloc_y33:
 mov ph_work_buf,d0
 mov d0,(ph_y33_ptr)
 ret [d2,d3,a2,a3],32

/* ph_load_y33: `call ph_load_y33,[d2,d3,a2,a3],36`, a0 = path, a1 = dst buf, d1 = expected crc -> d0 = 1 if ok. */
ph_load_y33:
 mov a1,(4,sp)                      /* dst */
 mov d1,(8,sp)                      /* expected crc */
 mov gd_mode,a1
 call fopen,[],4
 cmp 0,a0
 beq 8f
 mov a0,a3                          /* FILE* */
 mov (4,sp),a0                      /* dst */
 mov 1,d0
 mov PH_Y33_LEN + 1,d1
 mov a3,a1
 call fread,[d2,d3,a2,a3],24
 mov d0,d2                          /* bytes read */
 mov a3,a0
 call fclose,[d2,a2,a3],16
 cmp PH_Y33_LEN,d2
 bne 8f
 mov -1,d0
 mov (4,sp),a0
 mov PH_Y33_LEN,d1
 call sd_crc,[d2,d3],12
 not d0
 mov (8,sp),d1
 cmp d1,d0
 bne 8f
 mov 1,d0
 ret [d2,d3,a2,a3],36
8:
 clr d0
 ret [d2,d3,a2,a3],36

/* ph_quick_scan: `call ph_quick_scan,[d2,d3,a2,a3],24` from fb_open_color (shooting task).
 * Zero-malloc, <1ms read of C:\OM3MOD\PHYS.BIN (1,312 B) so rainbow bars appear on the VERY FIRST
 * Film Box open after boot (even before any half-press!). */
ph_quick_scan:
 movbu (PH_SCANNED),d0
 cmp 0,d0
 bne 9f
 mov (SECBITS),d0
 and 0x3ff,d0
 cmp 0x3ff,d0
 bne 9f
 mov (MS_A),d0
 cmp 61440,d0
 beq 1f
 mov (MS_B),d0
 cmp 61440,d0
 beq 1f
 mov (MS_C),d0
 cmp 61440,d0
 bne 9f
1:
 /* Serialize concurrent boot-worker (lg_wk) vs first half-press (ph_card) access to ph_buf. */
 clr d0
 call LOCK,[d2],8
 mov d0,a2
 movbu (PH_SCANNED),d0
 movbu (PH_SCANNING),d1
 or d1,d0
 cmp 0,d0
 bne 10f
 mov 1,d1
 movbu d1,(PH_SCANNING)
10:
 mov d0,d2
 mov a2,d0
 call UNLOCK,[d2],8
 cmp 0,d2
 bne 9f
 mov ph_path,a0
 mov gd_mode,a1
 call fopen,[],4
 cmp 0,a0
 beq 8f
 mov a0,a3
 mov ph_buf,a0
 mov 1,d0
 mov PH_LEN + 1,d1
 mov a3,a1
 call fread,[d2,d3,a2,a3],24
 mov d0,d2
 mov a3,a0
 call fclose,[d2,a2,a3],16
 cmp PH_LEN,d2
 bne 8f
 mov ph_buf,a0
 call ph_valid,[d2,d3,a2,a3],20
 cmp 0,d0
 beq 8f
 /* Populate ALL 20 slots via uncached addresses FIRST, then publish PH_HAVE/PH_SCANNED! */
 clr d2
2:
 mov d2,d0
 asl 6,d0
 add 32,d0
 mov ph_buf,a3
 add d0,a3
 movbu (4,a3),d1
 cmp 1,d1
 bne 4f
 mov (40,a3),d1
 cmp 0,d1
 beq 3f
 mov PH_ACTIVE,a0
 mov 1,d0
 movbu d0,(d2,a0)
3:
 mov (32,a3),d1
 cmp 0,d1
 beq 4f
 mov PH_HAS_PHF,a0
 mov 1,d0
 movbu d0,(d2,a0)
4:
 inc d2
 cmp 20,d2
 bcs 2b
 mov 1,d0
 movbu d0,(PH_HAVE)
 movbu d0,(PH_SCANNED)
 clr d0
 mov d0,(FB_CACHE)
 mov d0,(FB_CACHE+12)
8:
 clr d0
 movbu d0,(PH_SCANNING)
9:
 ret [d2,d3,a2,a3],24

/* ph_card: `call ph_card,[d2,d3,a2,a3],32` from lg_pr (after ex_live). */
ph_card:
 PVAL 9f
 mov (LPTR,a2),d0
 cmp 0,d0
 beq 9f
 mov d0,(4,sp)                      /* LPTR */
 mov a2,(8,sp)                      /* P */
 call hl_ok,[a2],16
 cmp 0,d0
 bne 9f

 call ph_diag_save,[d2,d3,a2,a3],24
 call ph_quick_scan,[d2,d3,a2,a3],24
 movbu (PH_HAVE),d0
 cmp 0,d0
 beq 20f
 mov (ph_grid_base),d0
 cmp 0,d0
 bne 20f
 mov 36864,d0
 call malloc,[],4
 mov a0,(ph_grid_base)

20:
 mov -1,d0
 mov d0,(ph_cur_slot)
 movbu (PH_HAVE),d0
 cmp 0,d0
 beq 28f
 mov (FB_OFF),d0
 cmp 0,d0
 bne 28f                            /* Film Box long-press OK turned filters OFF -> disable physical film! */
 mov (ex_rk),d2
 cmp 0,d2
 blt 28f
 cmp 4,d2
 bge 28f
 mov (8,sp),a2
 add d2,a2
 movbu (LIDX,a2),d1
 extb d1
 cmp 1,d1
 blt 28f
 cmp 5,d1
 bgt 28f
 mov d2,d0
 asl2 d0
 add d2,d0
 add d1,d0
 add -1,d0                          /* j = 5*k + v - 1 */
 mov PH_ACTIVE,a0
 movbu (d0,a0),d1
 cmp 1,d1
 bne 28f
 mov d0,(ph_cur_slot)               /* live active physical film slot (0..19) */
 /* A53 .PHF rolls never use MN10300 .Y33 LUT -> skip 20KB malloc + SD read on half-press! */
 mov PH_HAS_PHF,a0
 movbu (d0,a0),d1
 cmp 1,d1
 beq 28f
 mov (ph_loaded),d1
 cmp d0,d1
 beq 28f

 mov d0,d2
 mov -1,d1
 mov d1,(ph_loaded)
 call ph_alloc_y33,[d2,d3,a2,a3],32
 cmp 0,d0
 beq 28f
 mov d0,a1

 mov d2,d0
 clr d3
21:
 cmp 10,d0
 bcs 22f
 add -10,d0
 inc d3
 bra 21b
22:
 add 48,d3
 add 48,d0
 mov ph_y33_path,a0
 movbu d3,(11,a0)
 movbu d0,(12,a0)

 mov d2,d0
 asl 6,d0
 add 32,d0
 mov ph_buf,a3
 add d0,a3
 mov (40,a3),d1
 call ph_load_y33,[d2,d3,a2,a3],36
 cmp 0,d0
 beq 28f

 call FLUSH,[d2,d3],16
 mov d2,(ph_loaded)
28:
.ifdef OM3_A53_BENCH
 call a53_bench_check,[d2,d3,a2,a3],40
.endif
9:
 ret [d2,d3,a2,a3],32

/* ph_slot_flag: `call ph_slot_flag,[],0`, d0 = slot j (0..19) -> d0 = 0x40 if loaded physical slot, else 0. */
ph_slot_flag:
 cmp 20,d0
 bcc 8f
 mov PH_ACTIVE,a0
 movbu (d0,a0),d1
 cmp 1,d1
 bne 8f
 mov (ph_loaded),d1
 cmp d0,d1
 bne 8f
 mov (ph_y33_ptr),d1
 cmp 0,d1
 beq 8f
 mov 0x40,d0
 ret [],0
8:
 clr d0
 ret [],0

.macro PH_CLAMP reg
 cmp 255,\reg
 bls 991f
 cmp 0,\reg
 bge 990f
 clr \reg
 bra 991f
990:
 mov 255,\reg
991:
.endm

/* phys_run: `call phys_run,[d2,d3,a2,a3],88`, a0 = buffer record, d0 = flags | (j << 8)
 * Locals (all <= 68 < 72 where [d2,d3,a2,a3] are saved!):
 *   (4) slot_arg, (8) pairs, (12) H, (16) pitch, (20) bus, (24) y,
 *   (28) flags, (32) grain_q10, (36) rem_pairs, (40) lock_tok,
 *   (44) need_flush, (48) win_ptr, (52) seg_pairs, (56) tile_row_base,
 *   (60) x_mask, (64) seg_bus, (68) t_row0 */
phys_run:
 mov d0,(4,sp)
 .ifdef OM3_IS_CENTER_SHIFT
 /* Shift mode (XPan / 4-corner): never run 20MP fast-mode Y33 on burst frames! */
 mov (MF_CFG_SHIFT),d1
 cmp 0,d1
 bne 99f
 .endif
 .ifdef OM3_A53_BENCH
 /* Physical A53 darkroom owns this shot: skip redundant MN10300 fast-mode Y33 pass! */
 mov (a53_job_ready+0x40000000),d1
 cmp 0,d1
 bne 99f
 mov (a53_multi_mode+0x40000000),d1
 cmp 1,d1
 bne 1f
 mov (ph_cur_slot),d1
 cmp 20,d1
 bcc 1f
 mov PH_HAS_PHF,a1
 movbu (d1,a1),d1
 cmp 1,d1
 beq 99f
1:
 .endif
 movhu (16,a0),d0
 cmp 0x0c02,d0
 bne 99f
 mov (4,a0),d0
 cmp 0,d0
 bne 99f
 movhu (20,a0),d0
 cmp 64,d0
 bcs 99f
 cmp 8192,d0
 bhi 99f
 btst 3,d0
 bne 99f
 movhu (18,a0),d1
 cmp d0,d1
 bcs 99f
 btst 1,d1
 bne 99f
 add d1,d1
 mov d1,(16,sp)                     /* pitch */
 lsr 1,d0
 mov d0,(8,sp)                      /* pairs = W / 2 */
 movhu (22,a0),d1
 cmp 64,d1
 bcs 99f
 cmp 8192,d1
 bhi 99f
 mov d1,(12,sp)                     /* H */
 mov (a0),d1
 btst 3,d1
 bne 99f
 cmp 0x08000000,d1
 bcs 99f
 mov d1,(20,sp)                     /* bus */

 mov (4,sp),d1
 lsr 8,d1
 and 31,d1
 mov (ph_loaded),d2
 cmp d1,d2
 bne 99f
 mov (ph_y33_ptr),a0
 cmp 0,a0
 beq 99f
 mov (20,a0),d2
 cmp PH_MAGIC_V4,d2
 bne 99f

 asl 6,d1
 add 32,d1
 mov ph_buf,a1
 add d1,a1
 movbu (8,a1),d3
 mov d3,(28,sp)
 clr d2
 btst 0x10,d3                       /* enableGrain? */
 beq 1f
 movhu (18,a0),d2                   /* grain_q10 */
1:
 mov d2,(32,sp)
 clr d0
 mov d0,(24,sp)                     /* y = 0 */

 /* Initialize 128-byte uncached telemetry record */
 mov ph_diag+0x40000000,a1
 mov 0x474f4c50,d0                  /* "PLOG" */
 mov d0,(0,a1)
 mov 8,d0
 mov d0,(4,a1)                      /* dirty marker = 8 */
 mov (4,sp),d0
 lsr 8,d0
 and 31,d0
 mov d0,(8,a1)                      /* slot_j */
 mov (8,sp),d0
 add d0,d0
 mov d0,(12,a1)                     /* W */
 mov (12,sp),d0
 mov d0,(16,a1)                     /* H */
 mov (28,sp),d0
 mov d0,(20,a1)                     /* flags */
 mov (ph_y33_ptr),d0
 mov d0,(24,a1)
 clr d0
 mov d0,(28,a1)                     /* rows_done */
 mov d0,(32,a1)                     /* us_total */
 mov d0,(36,a1)                     /* us_row1 */
 mov d0,(40,a1)                     /* us_row64 */
 mov d0,(44,a1)                     /* us_hl_open0 */
 mov d0,(48,a1)                     /* us_lut0 */
 mov d0,(52,a1)                     /* us_flush0 */
 mov d0,(56,a1)                     /* aborted */
 call FLUSH,[d2,d3],16
 mov ph_diag+0x40000000,a1
 mov (USCLK),d0
 mov d0,(60,a1)                     /* t_start */

 /* Pass A + 2D Gaussian Blurs: build 128x96 Nyquist Eberhard (ph_grid_y) & Halation (ph_grid_h) maps (~18 ms!) */
 mov sp,a0
 call ph_spatial_prep,[d2,d3,a2,a3],48

ph_next_row:
 mov (8,sp),d0
 mov d0,(36,sp)                     /* rem_pairs */
 mov (20,sp),d0
 mov d0,(64,sp)                     /* seg_bus */
 clr d0
 mov d0,(60,sp)                     /* x_mask = 0 */
 mov d0,(ph_gx_acc)                 /* gx_acc = 0 (Q16 horizontal coarse index) */

 /* Compute coarse row pointers for y: gy = (y * 96) / H -> ph_eb_row, ph_hal_row */
 mov (24,sp),d0
 mov 96,d1
 mul d1,d0
 mov (12,sp),d1                     /* H */
 mov d0,d2
 clr d0
 mov d0,mdr
 divu d1,d2                         /* d2 = gy in [0..95] */
 asl 7,d2                           /* gy * 128 */
 mov (ph_grid_base),a0
 add d2,a0
 mov a0,(ph_eb_row)
 add 24576,a0
 mov a0,(ph_hal_row)

 /* 64x64x4B 3-ch C/M/Y grain tile row base = ph_y33_ptr + PH_TILE_OFF + (y & 63) * 256 */
 mov (ph_y33_ptr),a0
 add PH_TILE_OFF,a0
 mov (24,sp),d0
 and 63,d0
 asl 8,d0
 add d0,a0
 mov a0,(56,sp)

 mov (24,sp),d2
 cmp 0,d2
 bne ph_next_seg
 mov (USCLK),d2
 mov d2,(68,sp)

ph_next_seg:
 mov (64,sp),d1                     /* seg_bus */
 and 0x07ffffff,d1
 mov 0x08000000,d2
 sub d1,d2
 lsr 2,d2                           /* avail_pairs to 128 MB edge */
 mov (36,sp),d0
 cmp d2,d0
 bls 12f
 mov d2,d0
12:
 cmp 0,d0
 beq 99f
 mov d0,(52,sp)                     /* seg_pairs */
 mov d0,d1
 asl2 d1                            /* seg_bytes */

 mov (64,sp),d0
 call hl_open,[d2,d3,a2,a3],28
 mov d0,(40,sp)                     /* lock_tok */
 cmp 0,a0
 beq ph_unlock_exit

 mov a0,d0
 clr d1
 cmp 0xb8000000,d0
 bcs 14f
 add -0x40000000,d0
 mov 1,d1
14:
 mov d0,(48,sp)                     /* win_ptr */
 mov d1,(44,sp)                     /* need_flush */

 mov (24,sp),d2
 cmp 0,d2
 bne 15f
 mov (68,sp),d0
 mov (USCLK),d1
 sub d1,d0
 and 0x7fffffff,d0
 mov ph_diag+0x40000000,a1
 mov d0,(44,a1)                     /* us_hl_open0 */
 mov d1,(68,sp)
15:
 /* Sample 16 mid-row hardware ISP YCbYCr pairs into ph_diag+64 */
 mov (24,sp),d0
 mov (12,sp),d1
 lsr 1,d1
 cmp d1,d0
 bne 20f
 mov (52,sp),d0
 mov (8,sp),d1
 cmp d1,d0
 bne 20f
 mov d1,d2
 lsr 4,d2
 asl2 d2
 mov (48,sp),a0
 mov ph_diag+0x40000000+64,a1
 mov 16,d3
21:
 mov (0,a0),d0
 mov d0,(0,a1)
 add d2,a0
 add 4,a1
 add -1,d3
 bne 21b
20:
 mov (ph_y33_ptr),a3
 add PH_CBTAB_OFF,a3                /* a3 = cb_tab (cr_tab = a3 + 1024!) */
 mov (48,sp),a2                     /* pair ptr (IN-PLACE!) */
 mov (52,sp),d3                     /* pair counter = seg_pairs */

/* ZERO-MUL continuous chroma coupling + fused 3-channel C/M/Y dye-cloud grain (~45 insns/pair -> ~4.5s on 20MP!)
 *   a3 = cb_tab (+0..1023), a3+1024 = cr_tab (+0..1023)
 *   dY  = cb_tab[Cb].0 + cr_tab[Cr].0 (+ gY >> env_shift)
 *   dCb = cb_tab[Cb].1 + cr_tab[Cr].1 (+ gCb >> env_shift)
 *   dCr = cb_tab[Cb].2 + cr_tab[Cr].2 (+ gCr >> env_shift) */
ph_pair_smooth:
 movbu (1,a2),d0                    /* Cb */
 asl2 d0
 mov a3,a0
 add d0,a0                          /* a0 = &cb_tab[Cb] */
 movbu (3,a2),d0                    /* Cr */
 asl2 d0
 add 1024,d0
 mov a3,a1
 add d0,a1                          /* a1 = &cr_tab[Cr] */

 /* Compute dY (in d2) from 1D chroma coupling + Nyquist 2D Eberhard/MTF! */
 movbu (0,a0),d2
 extb d2
 movbu (0,a1),d0
 extb d0
 add d0,d2                          /* d2 = dY_chroma */

 /* Advance Q16 coarse gx index: gx = gx_acc >> 16 (0..127) */
 mov (ph_gx_acc),d0
 mov (ph_gx_step),d1
 add d0,d1
 mov d1,(ph_gx_acc)
 lsr 16,d0                          /* d0 = gx [0..127] */
 mov d0,(ph_gx_cur)

 /* 2D Eberhard + MTF skirt: dY_eb = ((eb_sum * Y0) >> 8) - eb_row[gx] */
 mov (ph_eb_sum),d1
 cmp 0,d1
 beq 25f
 movbu (0,a2),d0
 mul d1,d0
 asr 8,d0
 mov (ph_eb_row),a0
 mov (ph_gx_cur),d1
 movbu (d1,a0),d1                   /* eb_bg = (ebEdge*G_edge + ebMacro*G_macro) >> 8 */
 sub d1,d0
 add d0,d2                          /* d2 += dY_eb */
25:
 /* 2D Halation (fast-skip 95%+ of pixels where hal == 0!) */
 clr d0
 mov d0,(ph_h_cb)
 mov d0,(ph_h_cr)
 mov (ph_hal_str),d1
 cmp 0,d1
 beq 26f
 mov (ph_hal_row),a0
 mov (ph_gx_cur),d0
 movbu (d0,a0),d0                   /* h = G_hal[gy][gx] */
 cmp 0,d0
 beq 26f
 mov d0,d1
 mov (ph_hal_str),d0
 mul d1,d0
 asr 9,d0
 add d0,d2                          /* dY += (h * hal_str) >> 9 */
 mov (ph_hal_cr),d0
 mul d1,d0
 asr 9,d0
 mov d0,(ph_h_cr)
 mov (ph_hal_cb),d0
 mul d1,d0
 asr 9,d0
 mov d0,(ph_h_cb)
26:
 /* Check grain_q10 == 0? */
 mov (32,sp),d0
 cmp 0,d0
 beq ph_apply_nograin

 /* Grain ON: load tile ptr into a0, env_shift = ph_env_shift[Y0] in d1 */
 movbu (0,a2),d0
 mov ph_env_shift,a0
 movbu (d0,a0),d1                   /* d1 = env_shift (0, 1, 2) */
 mov (56,sp),a0
 mov (60,sp),d0
 asl2 d0
 add d0,a0                          /* a0 = &tile[y&63][x&63] */

 /* Independent isotropic per-pixel luma grain: byte 0 = gY0 (even px), byte 3 = gY1 (odd px)! */
 mov d2,(4,sp)                      /* save dY_base = dY_chroma + dY_eb + dY_hal */
 movbu (0,a0),d0                    /* gY0 */
 extb d0
 asr d1,d0
 add d0,d2
 movbu (0,a2),d0
 add d2,d0
 PH_CLAMP d0
 movbu d0,(0,a2)
 mov (4,sp),d2                      /* reload dY_base */
 movbu (3,a0),d0                    /* gY1 */
 extb d0
 asr d1,d0
 add d0,d2
 movbu (2,a2),d0
 add d2,d0
 PH_CLAMP d0
 movbu d0,(2,a2)

 /* Save gCb>>shift + h_cb in (4,sp) and gCr>>shift + h_cr in d2 */
 movbu (1,a0),d0
 extb d0
 asr d1,d0
 mov (ph_h_cb),d2
 add d2,d0
 mov d0,(4,sp)
 movbu (2,a0),d2
 extb d2
 asr d1,d2
 mov (ph_h_cr),d0
 add d0,d2

 /* Reload a0 = &cb_tab[Cb] (a1 is still &cr_tab[Cr]!) */
 movbu (1,a2),d0
 asl2 d0
 mov a3,a0
 add d0,a0

 /* Cb += cb_tab.1 + cr_tab.1 + gCb_grain + h_cb */
 movbu (1,a0),d0
 extb d0
 movbu (1,a1),d1
 extb d1
 add d1,d0
 mov (4,sp),d1
 add d1,d0
 movbu (1,a2),d1
 add d1,d0
 PH_CLAMP d0
 movbu d0,(1,a2)

 /* Cr += cb_tab.2 + cr_tab.2 + gCr_grain + h_cr (d2) */
 movbu (2,a0),d0
 extb d0
 movbu (2,a1),d1
 extb d1
 add d1,d0
 add d2,d0
 movbu (3,a2),d1
 add d1,d0
 PH_CLAMP d0
 movbu d0,(3,a2)

 mov (60,sp),d0
 inc d0
 and 63,d0
 mov d0,(60,sp)
 add 4,a2
 add -1,d3
 bne ph_pair_smooth
 bra ph_row_done

ph_apply_nograin:
 movbu (0,a2),d0
 add d2,d0
 PH_CLAMP d0
 movbu d0,(0,a2)
 movbu (2,a2),d0
 add d2,d0
 PH_CLAMP d0
 movbu d0,(2,a2)

 /* Reload a0 = &cb_tab[Cb] (clobbered by Eberhard/Halation) */
 movbu (1,a2),d0
 asl2 d0
 mov a3,a0
 add d0,a0

 movbu (1,a0),d0
 extb d0
 movbu (1,a1),d1
 extb d1
 add d1,d0
 mov (ph_h_cb),d1
 add d1,d0
 movbu (1,a2),d1
 add d1,d0
 PH_CLAMP d0
 movbu d0,(1,a2)

 movbu (2,a0),d0
 extb d0
 movbu (2,a1),d1
 extb d1
 add d1,d0
 mov (ph_h_cr),d1
 add d1,d0
 movbu (3,a2),d1
 add d1,d0
 PH_CLAMP d0
 movbu d0,(3,a2)

 add 4,a2
 add -1,d3
 bne ph_pair_smooth

ph_row_done:
 mov (24,sp),d0
 cmp 0,d0
 bne 30f
 mov (68,sp),d0
 mov (USCLK),d1
 sub d1,d0
 and 0x7fffffff,d0
 mov ph_diag+0x40000000,a1
 mov d0,(48,a1)                     /* us_lut0 */
 mov d1,(68,sp)
30:
 mov (44,sp),d0
 cmp 0,d0
 beq 31f
 call FLUSH,[d2,d3],16
31:
 mov (40,sp),d0
 call UNLOCK,[d2],8

 mov (52,sp),d0                     /* seg_pairs */
 mov (36,sp),d1                     /* rem_pairs */
 sub d0,d1
 mov d1,(36,sp)
 cmp 0,d1
 beq 315f
 asl2 d0
 mov (64,sp),d1
 add d0,d1
 mov d1,(64,sp)
 bra ph_next_seg

315:
 mov (16,sp),d0
 mov (20,sp),d1
 add d0,d1
 mov d1,(20,sp)
 mov (24,sp),d0
 inc d0
 mov d0,(24,sp)

 mov ph_diag+0x40000000,a1
 mov d0,(28,a1)                     /* rows_done */
 mov (60,a1),d1                     /* t_start */
 mov (USCLK),d2
 sub d2,d1
 and 0x7fffffff,d1
 mov d1,(32,a1)                     /* us_total */
 cmp 1,d0
 bne 32f
 mov d1,(36,a1)                     /* us_row1 */
 mov (68,sp),d0
 sub d2,d0
 and 0x7fffffff,d0
 mov d0,(52,a1)                     /* us_flush0 */
 bra 33f
32:
 cmp 64,d0
 bne 33f
 mov d1,(40,a1)                     /* us_row64 */
33:
 mov 7500000,d2                     /* 7.5 seconds hard safety cutoff */
 cmp d2,d1
 bcs 34f
 mov 1,d2
 mov d2,(56,a1)                     /* aborted = 1 */
 bra 99f
34:
 mov (24,sp),d0
 mov (12,sp),d1
 cmp d1,d0
 bcs ph_next_row
 bra 99f

ph_unlock_exit:
 mov (40,sp),d0
 call UNLOCK,[d2],8
99:
 ret [d2,d3,a2,a3],88

/* ph_blur_128x96: `call ph_blur_128x96,[d2,d3,a2,a3],24`, a0 = 128x96 u8 grid (in-place separable [1,2,1]>>2). */
ph_blur_128x96:
 mov a0,(4,sp)                      /* grid_ptr */
 /* Pass 1: horizontal blur on 96 rows */
 mov a0,a2                          /* row_ptr */
 mov 96,d3                          /* row counter */
10:
 mov ph_blur_tmp,a1
 /* x = 0 (clamp left) */
 movbu (0,a2),d0
 mov d0,d1
 add d0,d0
 add d1,d0                          /* 3 * row[0] */
 movbu (1,a2),d1
 add d1,d0
 add 2,d0
 lsr 2,d0
 movbu d0,(0,a1)
 inc a1
 /* x = 1..126 */
 mov a2,a0
 inc a0
 mov 126,d2
11:
 movbu (-1,a0),d0
 movbu (0,a0),d1
 add d1,d1
 add d1,d0
 movbu (1,a0),d1
 add d1,d0
 add 2,d0
 lsr 2,d0
 movbu d0,(0,a1)
 inc a0
 inc a1
 add -1,d2
 bne 11b
 /* x = 127 (clamp right) */
 movbu (-1,a0),d0
 movbu (0,a0),d1
 add d1,d0
 add d1,d1
 add d1,d0                          /* row[126] + 3 * row[127] */
 add 2,d0
 lsr 2,d0
 movbu d0,(0,a1)
 /* Copy 128 B (32 words) from ph_blur_tmp back to row_ptr */
 mov ph_blur_tmp,a0
 mov a2,a1
 mov 32,d2
12:
 mov (0,a0),d0
 mov d0,(0,a1)
 add 4,a0
 add 4,a1
 add -1,d2
 bne 12b
 add 128,a2
 add -1,d3
 bne 10b

 /* Pass 2: vertical blur on 128 cols */
 mov (4,sp),a2                      /* col_ptr */
 mov 128,d3                         /* col counter */
20:
 mov ph_blur_tmp,a1
 /* y = 0 (clamp top) */
 movbu (0,a2),d0
 mov d0,d1
 add d0,d0
 add d1,d0                          /* 3 * col[0] */
 movbu (128,a2),d1
 add d1,d0
 add 2,d0
 lsr 2,d0
 movbu d0,(0,a1)
 inc a1
 /* y = 1..94 */
 mov a2,a0
 add 128,a0
 mov 94,d2
21:
 movbu (-128,a0),d0
 movbu (0,a0),d1
 add d1,d1
 add d1,d0
 movbu (128,a0),d1
 add d1,d0
 add 2,d0
 lsr 2,d0
 movbu d0,(0,a1)
 add 128,a0
 inc a1
 add -1,d2
 bne 21b
 /* y = 95 (clamp bottom) */
 movbu (-128,a0),d0
 movbu (0,a0),d1
 add d1,d0
 add d1,d1
 add d1,d0                          /* col[94] + 3 * col[95] */
 add 2,d0
 lsr 2,d0
 movbu d0,(0,a1)
 /* Copy 96 B from ph_blur_tmp back to col_ptr (stride 128) */
 mov ph_blur_tmp,a0
 mov a2,a1
 mov 96,d2
22:
 movbu (0,a0),d0
 movbu d0,(0,a1)
 inc a0
 add 128,a1
 add -1,d2
 bne 22b
 inc a2
 add -1,d3
 bne 20b
 ret [d2,d3,a2,a3],24

/* ph_spatial_prep: `call ph_spatial_prep,[d2,d3,a2,a3],48`, a0 = phys_run sp.
 * Builds 128x96 Nyquist Eberhard (ph_grid_y) and Halation (ph_grid_h) maps (~30 ms total). */
ph_spatial_prep:
 mov a0,(4,sp)                      /* parent_sp */
 /* ph_gx_step = (128 << 16) / pairs; row_bytes = pairs << 2 */
 mov (8,a0),d1                      /* pairs */
 mov d1,d0
 asl2 d0
 mov d0,(28,sp)                     /* row_bytes */
 mov 0x00800000,d2
 clr d0
 mov d0,mdr
 divu d1,d2
 mov d2,(ph_gx_step)

 /* Read stock spatial params from ph_y33_ptr header +40..45 */
 mov (ph_y33_ptr),a1
 movbu (40,a1),d0                   /* ebEdge */
 mov d0,(8,sp)
 movbu (41,a1),d1                   /* ebMacro */
 mov d1,(12,sp)
 add d1,d0
 mov d0,(ph_eb_sum)
 movbu (42,a1),d2                   /* halStr */
 mov d2,(ph_hal_str)
 movbu (43,a1),d1                   /* halThr */
 mov d1,(16,sp)
 movbu (44,a1),d1                   /* halCr i8 */
 extb d1
 mov d1,(ph_hal_cr)
 movbu (45,a1),d1                   /* halCb i8 */
 extb d1
 mov d1,(ph_hal_cb)

 /* Skip Pass A + blurs if both Eberhard and Halation are disabled or heap grid unavailable */
 mov (ph_grid_base),d1
 cmp 0,d1
 bne 29f
 clr d0
 mov d0,(ph_eb_sum)
 mov d0,(ph_hal_str)
 bra 99f
29:
 or d2,d0
 cmp 0,d0
 beq 99f

 /* Pass A: sample 96 rows x 128 cols (read-only hl_open, zero FLUSH) */
 clr d0
 mov d0,(20,sp)                     /* gy = 0 */
30:
 mov (4,sp),a0                      /* parent_sp */
 mov (20,sp),d0                     /* gy */
 mov (12,a0),d1                     /* H */
 mul d1,d0
 mov d0,d2
 clr d0
 mov d0,mdr
 mov 96,d1
 divu d1,d2                         /* d2 = y = (gy * H) / 96 */
 mov (16,a0),d0                     /* stride */
 mul d2,d0
 mov (20,a0),d1                     /* bus */
 add d1,d0                          /* d0 = row_bus */
 mov (28,sp),d1                     /* row_bytes */

 /* If this 1 coarse row crosses a 128 MB bus window edge, duplicate prev row */
 mov d0,d2
 and 0x07ffffff,d2
 add d1,d2
 mov 0x08000000,d3
 cmp d3,d2
 bhi 40f

 call hl_open,[d2,d3,a2,a3],28
 mov d0,(24,sp)                     /* lock_tok */
 cmp 0,a0
 beq 39f
 mov a0,d0
 cmp 0xb8000000,d0
 bcs 32f
 add -0x40000000,d0                 /* cached read-only ptr */
32:
 mov d0,a3                          /* win_ptr */
 mov (20,sp),d0                     /* gy */
 asl 7,d0                           /* gy * 128 */
 mov (ph_grid_base),a1
 add d0,a1
 mov a1,a2
 add 24576,a2
 mov (4,sp),a0
 mov (8,a0),d3                      /* pairs */
 clr d2                             /* gx = 0..127 */
33:
 mov d2,d0
 mul d3,d0
 lsr 7,d0                           /* pair_idx = (gx * pairs) >> 7 */
 asl2 d0                            /* byte_off */
 movbu (d0,a3),d0                   /* Y0 */
 movbu d0,(0,a1)
 mov (16,sp),d1                     /* halThr */
 sub d1,d0
 bgt 34f
 clr d0
 bra 35f
34:
 asl2 d0
 cmp 255,d0
 ble 35f
 mov 255,d0
35:
 movbu d0,(0,a2)
 inc a1
 inc a2
 inc d2
 cmp 128,d2
 bne 33b
 mov (24,sp),d0
 call UNLOCK,[d2],8
 bra 45f

39:
 mov (24,sp),d0
 call UNLOCK,[d2],8
40:
 /* Fallback for boundary-crossing coarse row: copy gy-1 (or zero if gy==0) */
 mov (20,sp),d0
 asl 7,d0
 mov (ph_grid_base),a1
 add d0,a1
 mov a1,a2
 add 24576,a2
 mov 32,d2
 cmp 0,d0
 beq 42f
41:
 mov (-128,a1),d0
 mov d0,(0,a1)
 mov (-128,a2),d0
 mov d0,(0,a2)
 add 4,a1
 add 4,a2
 add -1,d2
 bne 41b
 bra 45f
42:
 clr d0
43:
 mov d0,(0,a1)
 mov d0,(0,a2)
 add 4,a1
 add 4,a2
 add -1,d2
 bne 43b

45:
 mov (20,sp),d0
 inc d0
 mov d0,(20,sp)
 cmp 96,d0
 bne 30b

 /* Pass B: 2x Gaussian blur on grid_h (2D Halation halo, sigma ~45 px at 20MP) */
 mov (ph_hal_str),d0
 cmp 0,d0
 beq 60f
 mov (ph_grid_base),a0
 add 24576,a0
 call ph_blur_128x96,[d2,d3,a2,a3],24
 mov (ph_grid_base),a0
 add 24576,a0
 call ph_blur_128x96,[d2,d3,a2,a3],24

60:
 /* Pass C: Eberhard + MTF blurs (1x G_edge on grid_y, 4x G_macro on grid_m) + pre-combine */
 mov (ph_eb_sum),d0
 cmp 0,d0
 beq 99f
 mov (ph_grid_base),a0
 mov a0,a1
 add 12288,a1
 mov 3072,d2                        /* 12288 / 4 words */
61:
 mov (0,a0),d0
 mov d0,(0,a1)
 add 4,a0
 add 4,a1
 add -1,d2
 bne 61b

 mov (ph_grid_base),a0
 call ph_blur_128x96,[d2,d3,a2,a3],24
 mov (ph_grid_base),a0
 add 12288,a0
 call ph_blur_128x96,[d2,d3,a2,a3],24
 mov (ph_grid_base),a0
 add 12288,a0
 call ph_blur_128x96,[d2,d3,a2,a3],24
 mov (ph_grid_base),a0
 add 12288,a0
 call ph_blur_128x96,[d2,d3,a2,a3],24
 mov (ph_grid_base),a0
 add 12288,a0
 call ph_blur_128x96,[d2,d3,a2,a3],24

 /* Pre-combine grid_y[i] = (ebEdge * G_edge[i] + ebMacro * G_macro[i]) >> 8 */
 mov (ph_grid_base),a0
 mov a0,a1
 add 12288,a1
 mov a1,a2
 mov (8,sp),d2                      /* ebEdge */
 mov (12,sp),d3                     /* ebMacro */
70:
 movbu (0,a0),d0
 mul d2,d0
 movbu (0,a1),d1
 mul d3,d1
 add d1,d0
 lsr 8,d0
 movbu d0,(0,a0)
 inc a0
 inc a1
 cmp a2,a0
 bne 70b

99:
 ret [d2,d3,a2,a3],48

/* ph_diag_save: writes 128-byte ph_diag to C:\OM3MOD\PHYSLOG.BIN. */
ph_diag_save:
 mov ph_diag+0x40000000,a0
 mov (4,a0),d0
 cmp 8,d0
 bne 9f
 clr d0
 mov d0,(4,a0)
 mov ph_log_path,a0
 mov lg_mw,a1
 call fopen,[],4
 cmp 0,a0
 beq 9f
 mov a0,a3
 mov ph_diag+0x40000000,a0
 mov 1,d0
 mov 128,d1
 mov a3,a1
 call fwrite,[d2,d3,a2,a3],24
 mov a3,a0
 call fclose,[d2,a2,a3],16
9:
 ret [d2,d3,a2,a3],24

/* ------------------------------------------------------------------ Static tables & RAM buffers (.ext13) */
 .balign 4
ph_loaded:
 .long -1
ph_cur_slot:
 .long -1
ph_y33_ptr:
 .long 0
/* Dedicated 64-byte-aligned uncached-ONLY block: NEVER shares an L1 cache line with cached vars! */
.balign 64
ph_active:
 .space 20
ph_has_phf:
 .space 20
ph_scanned:
 .byte 0
ph_have:
 .byte 0
ph_scanning:
 .byte 0
.balign 64
.set PH_ACTIVE,   ph_active   + 0x40000000
.set PH_HAS_PHF,  ph_has_phf  + 0x40000000
.set PH_SCANNED,  ph_scanned  + 0x40000000
.set PH_HAVE,     ph_have     + 0x40000000
.set PH_SCANNING, ph_scanning + 0x40000000
ph_path:
 .asciz "C:\\OM3MOD\\PHYS.BIN"
ph_y33_path:
 .asciz "C:\\OM3MOD\\P00.Y33"
ph_log_path:
 .asciz "C:\\OM3MOD\\PHYSLOG.BIN"
 .balign 4
ph_buf:
 .space PH_LEN + 4
 .balign 64
ph_diag:
 .space 128
 .balign 64
ph_work_buf:
 .space PH_Y33_LEN + 4
 .balign 4
ph_env_shift:
 /* Bell-shaped 5-level non-uniform film grain envelope (0% in pure black & pure white, 100% peak in midtones):
  * 0..19: >>4 (0%), 20..35: >>3 (12%), 36..59: >>2 (25%), 60..89: >>1 (50%),
  * 90..169: >>0 (100%), 170..204: >>1 (50%), 205..229: >>2 (25%), 230..244: >>3 (12%), 245..255: >>4 (0%). */
 .byte 4,4,4,4,4,4,4,4,4,4,4,4,4,4,4,4
 .byte 4,4,4,4,3,3,3,3,3,3,3,3,3,3,3,3
 .byte 3,3,3,3,2,2,2,2,2,2,2,2,2,2,2,2
 .byte 2,2,2,2,2,2,2,2,2,2,2,2,1,1,1,1
 .byte 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1
 .byte 1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0
 .byte 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
 .byte 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
 .byte 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
 .byte 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
 .byte 0,0,0,0,0,0,0,0,0,0,1,1,1,1,1,1
 .byte 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1
 .byte 1,1,1,1,1,1,1,1,1,1,1,1,1,2,2,2
 .byte 2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2
 .byte 2,2,2,2,2,2,3,3,3,3,3,3,3,3,3,3
 .byte 3,3,3,3,3,4,4,4,4,4,4,4,4,4,4,4
 .balign 4
ph_gx_acc:
 .long 0
ph_gx_step:
 .long 0
ph_gx_cur:
 .long 0
ph_eb_row:
 .long 0
ph_hal_row:
 .long 0
ph_eb_sum:
 .long 0
ph_hal_str:
 .long 0
ph_hal_cr:
 .long 0
ph_hal_cb:
 .long 0
ph_h_cb:
 .long 0
ph_h_cr:
 .long 0
 .balign 4
ph_blur_tmp:
 .space 128
 .balign 4
ph_grid_base:
 .long 0

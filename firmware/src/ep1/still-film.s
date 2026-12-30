/* E068 BODY 2.6 Physical Film Engine v2.
   The SD loader calls film_setup with d0=ART index (0..5), a0=verified OM4H.
   Nothing in the still pass reads the card or the loader scratch.

   Fixed entry offsets from `still.setup` (0x6f346800):
     +0x000 : film_setup   (load-time table & tile builder)
     +0x200 : buffered     (Pin Hole branch hook)
     +0x280 : soft_frame   (Soft Focus full-frame hook)
     +0x300 : grain_frame  (Grainy Film full-frame hook)
     +0x400 : spatial      (main 12MP YUYV 4:2:2 physical still pass) */
.text
.global film_setup
film_setup:
    jmp film_setup_body

/* Body Pin Hole branch after successful development. Frame is sp+8,
   d2 is the shooting context. Replay the original call on other looks. */
.org 0x200
buffered:
    mov d2,a0
    mov (28,sp),a1
    movhu (16,sp),d0
    movhu (18,sp),d1
    call spatial,[d2,d3,a2,a3],80
    cmp 3,d0
    beq original
    jmp apply_return
original:
    mov d3,a0
    call make_map,[d2,d3,a2,a3],80
    jmp map_return

/* ART2 (Soft Focus) full-frame hook at 0x6f56f75f, right after RAW develop
   completes and BEFORE Olympus's 5-pass Soft Focus blur/diffusion blend.
   When an OM4H physical film is loaded, stock Soft Focus is 100% bypassed!
   When no OM4H film is loaded (d0 == 3), falls back to stock 0x6f56f765. */
.org 0x280
soft_frame:
    mov d0,d1
    exthu d1
    cmp 0,d1
    bne soft_err
    mov (4,a2),a1
    mov (76,a2),a0
    mov 4032,d0
    mov 3024,d1
    call spatial,[d2,d3,a2,a3],80
    cmp 3,d0
    beq soft_native
    cmp 2,d0
    beq soft_err
    mov a2,a0
    call preview,[d2,d3,a2,a3],60
soft_err:
    jmp soft_return
soft_native:
    clr d0
    jmp soft_stock

/* ART5 (Grainy Film) full-frame hook at 0x6f56fa62, right after RAW develop
   completes and BEFORE Olympus's coarse digital grain overlay.
   When an OM4H physical film is loaded, stock Grainy Film grain is 100% bypassed
   and replaced by our smooth neutral silver-halide luma grain + halation + Eberhard! */
.org 0x300
grain_frame:
    mov d2,d1
    exthu d1
    cmp 0,d1
    bne grain_fail
    mov (4,a2),a1
    mov (76,a2),a0
    mov 4032,d0
    mov 3024,d1
    call spatial,[d2,d3,a2,a3],80
    cmp 3,d0
    beq grain_native
    cmp 2,d0
    beq grain_done
    mov a2,a0
    call preview,[d2,d3,a2,a3],60
grain_done:
    mov d0,d2
    jmp grain_return
grain_fail:
    jmp grain_err
grain_native:
    clr d0
    clr d2
    jmp grain_stock

/* ============================================================================
   spatial(d0=w, d1=h, a0=ctx, a1=cancel) -> d0: 0=done, 2=cancelled, 3=native
   Stack frame: 112 local bytes (called with 128, leaving 16 bytes for calls).
     (0,sp)  w           (4,sp)  h           (8,sp)  cancel      (12,sp) params_slot
     (16,sp) tiles_slot  (20,sp) gw          (24,sp) gh          (28,sp) flags
     (32,sp) cur_y       (36,sp) cur_x/row_b (40,sp) y_mod16/dy  (44,sp) row_end
     (48,sp) grain_phase (52,sp) tile_x      (56,sp) span_end    (60,sp) hal_right
     (64,sp) eb_cur      (68,sp) eb_step     (72,sp) eb_right    (76,sp) row_eb_ptr
     (80,sp) px_Y0       (84,sp) px_Cb       (88,sp) px_Y1       (92,sp) px_Cr
     (96,sp) dY_ch       (100,sp) tmp_a      (104,sp) tmp_b      (108,sp) tmp_c
   ============================================================================ */
.org 0x400
spatial:
    add -56,sp
    mov d0,(112,sp)
    mov d1,(4,sp)
    mov a1,(8,sp)
    cmp 16,d0
    bcs sp_skip
    cmp 4032,d0
    bhi sp_skip
    btst 3,d0
    bne sp_skip
    cmp 16,d1
    bcs sp_skip
    cmp 3024,d1
    bhi sp_skip
    btst 1,d1
    bne sp_skip
    movhu (28216,a0),d0
    add -69,d0
    cmp 9,d0
    bcs 1f
    add -9,d0
1:
    cmp 5,d0
    bhi sp_skip
    mov art_slots,a0
    movbu (d0,a0),d0
    cmp 5,d0
    bhi sp_skip
    asl 12,d0
    mov params,a3
    add d0,a3
    mov (a3),d1
    cmp 0x354d4c46,d1
    beq sp_loaded
sp_skip:
    mov 3,d0
    add 56,sp
    ret [d2,d3,a2,a3],80

sp_cancel:
    mov 2,d0
    add 56,sp
    ret [d2,d3,a2,a3],80

sp_loaded:
    mov a3,(12,sp)
    asl2 d0
    add tiles,d0
    mov d0,(16,sp)
    /* Advance per-shot grain phase (u16 at +8..+9; byte +11 holds hal_min_idx) */
    movhu (8,a3),d0
    add 1760,d0
    and 16352,d0
    movhu d0,(8,a3)
    mov d0,(48,sp)
    movbu (12,a3),d0
    mov d0,(28,sp)

    /* Grid dimensions: gw = ((w+15)>>4)+1, gh = ((h+15)>>4)+1 */
    .macro sp_nodes dim,dst
    mov (\dim,sp),d0
    add 15,d0
    lsr 4,d0
    inc d0
    mov d0,(\dst,sp)
    .endm
    sp_nodes 112,20
    sp_nodes 4,24

    /* ------------------------------------------------------------------------
       Pass 1: Unified 16-sample-per-cell extraction (1/16 image bandwidth!)
       - Writes hal_raw (with 1-cell border guard) -> raw_grid (eb_grid)
       - Writes eb_raw (interior gw x gh)          -> wide_grid
       Skip Pass 1 completely if neither halation (bit 1) nor Eberhard (bit 2).
       ------------------------------------------------------------------------ */
    mov (28,sp),d0
    and 6,d0
    bne 1f
    jmp sp_render
1:
    mov raw_grid,a2
    mov -16,d0
    mov d0,(32,sp)          /* cy = -16 .. gh*16 */
    mov (4,a3),d3           /* d3 = halThr */
    clr d0
    mov d0,(100,sp)         /* gy_idx = 0 .. gh+1 */
p1_row:
    mov (8,sp),a0
    mov (a0),d0
    cmp 0,d0
    beq 1f
    jmp sp_cancel
1:
    mov -16,d0
    mov d0,(36,sp)          /* cx = -16 .. gw*16 */
    clr d0
    mov d0,(104,sp)         /* gx_idx = 0 .. gw+1 */
p1_node:
    clr d2                  /* d2 = acc_h */
    clr d0
    mov d0,(108,sp)         /* (108,sp) = acc_y */
    mov -4,d0
    mov d0,(40,sp)          /* dy = -4, +4 (2x2 isotropic cell sampling: 4x faster Pass 1!) */
p1_srow:
    mov (32,sp),d0
    mov (40,sp),d1
    add d1,d0
    .macro sp_bound dim
    mov (\dim,sp),d1
    cmp 0,d0
    bge 1f
    clr d0
1:
    cmp d1,d0
    bcs 2f
    mov d1,d0
    add -1,d0
2:
    .endm
    sp_bound 4
    mov (112,sp),d1
    mul d1,d0
    add d0,d0
    mov image,a0
    add d0,a0
    mov -4,a1               /* dx = -4, +4 */
p1_sx:
    mov (36,sp),d0
    mov a1,d1
    add d1,d0
    sp_bound 112
    add d0,d0
    movbu (d0,a0),d0        /* Y */
    mov (108,sp),d1
    add d0,d1
    mov d1,(108,sp)         /* acc_y += Y */
    sub d3,d0
    ble 1f
    cmp 64,d0
    ble 2f
    mov 64,d0
2:
    add d0,d2               /* acc_h += clamp(Y - halThr, 0, 64) */
1:
    add 8,a1
    cmp 12,a1
    bne p1_sx
    mov (40,sp),d0
    add 8,d0
    mov d0,(40,sp)
    cmp 12,d0
    bne p1_srow

    /* Write hal_raw = min(255, acc_h) -> (a2) (4 samples * [0..64] = [0..256]) */
    cmp 255,d2
    ble 1f
    mov 255,d2
1:
    movbu d2,(a2)
    inc a2

    /* If interior (1 <= gy_idx <= gh && 1 <= gx_idx <= gw), write acc_y>>2 -> wide_grid */
    mov (100,sp),d0
    add -1,d0
    mov (24,sp),d1
    cmp d1,d0
    bcc p1_next_x
    mov (104,sp),d2
    add -1,d2
    mov (20,sp),d1
    cmp d1,d2
    bcc p1_next_x
    asl 8,d0
    add d2,d0
    mov wide_grid,a0
    add d0,a0
    mov (108,sp),d0
    lsr 2,d0
    movbu d0,(a0)

p1_next_x:
    mov (104,sp),d0
    inc d0
    mov d0,(104,sp)
    mov (36,sp),d0
    add 16,d0
    mov d0,(36,sp)
    mov (20,sp),d1
    asl 4,d1
    cmp d1,d0
    bgt p1_next_y
    jmp p1_node
p1_next_y:
    mov (20,sp),d0
    add 2,d0
    sub d0,a2
    add 256,a2
    mov (100,sp),d0
    inc d0
    mov d0,(100,sp)
    mov (32,sp),d0
    add 16,d0
    mov d0,(32,sp)
    mov (24,sp),d1
    asl 4,d1
    cmp d1,d0
    bgt p2_grids
    jmp p1_row

    /* ------------------------------------------------------------------------
       Pass 2A: Near halation [1 2 1] 2D Gaussian: raw_grid -> blur_grid
       ------------------------------------------------------------------------ */
p2_grids:
    mov (28,sp),d0
    btst 2,d0               /* bit 1 = has_hal */
    beq p2_eb
    mov raw_grid,a0
    mov blur_grid,a1
    mov (24,sp),d3
p2h_row:
    mov (20,sp),d2
p2h_node:
    .macro sp_w off,sh
    movbu (\off,a0),d1
    .if \sh
    asl \sh,d1
    .endif
    add d1,d0
    .endm
    mov 8,d0
    sp_w 0,0
    sp_w 1,1
    sp_w 2,0
    sp_w 256,1
    sp_w 257,2
    sp_w 258,1
    sp_w 512,0
    sp_w 513,1
    sp_w 514,0
    lsr 4,d0
    movbu d0,(a1)
    inc a0
    inc a1
    add -1,d2
    bne p2h_node
    mov (20,sp),d0
    add 256,a0
    add 256,a1
    sub d0,a0
    sub d0,a1
    add -1,d3
    bne p2h_row

    /* ------------------------------------------------------------------------
       Pass 2B: 2D Eberhard Adjacency (wide_grid holds eb_raw!)
       1) In-place [1 2 1]/4 H+V on wide_grid -> G_edge
       2) Copy G_edge (wide_grid) -> eb_grid
       3) In-place [1 2 3 4 3 2 1]/16 H+V on wide_grid -> G_macro
       4) Combine eb_grid = (ebEdge * eb_grid + ebMacro * wide_grid + 128) >> 8
       ------------------------------------------------------------------------ */
p2_eb:
    mov (28,sp),d0
    btst 4,d0               /* bit 2 = has_eb */
    bne 1f
    jmp p2_wide_hal
1:
    mov wide_grid,a0
    mov (20,sp),d0
    mov (24,sp),d1
    call blur121_inplace,[d2,d3,a2,a3],32
    mov wide_grid,a0
    mov eb_grid,a1
    mov (20,sp),d0
    mov (24,sp),d1
    call copy_grid,[d2,d3,a2,a3],20
    mov wide_grid,a0
    mov (20,sp),d0
    mov (24,sp),d1
    call spread7_inplace,[d2,d3,a2,a3],40

    /* Combine eb_grid[i] = (ebEdge * eb_grid[i] + ebMacro * wide_grid[i] + 128) >> 8 */
    mov (12,sp),a3
    movbu (13,a3),d0        /* ebEdge */
    mov d0,(100,sp)
    movbu (14,a3),d0        /* ebMacro */
    mov d0,(104,sp)
    mov eb_grid,a0
    mov wide_grid,a1
    mov (24,sp),d3
p2e_row:
    mov (20,sp),d2
p2e_col:
    movbu (a0),d0
    mov (100,sp),d1
    mul d1,d0
    movbu (a1),d1
    mov d0,(108,sp)
    mov (104,sp),d0
    mul d0,d1
    mov (108,sp),d0
    add d1,d0
    add 128,d0
    lsr 8,d0
    movbu d0,(a0)
    inc a0
    inc a1
    add -1,d2
    bne p2e_col
    mov (20,sp),d0
    add 256,a0
    add 256,a1
    sub d0,a0
    sub d0,a1
    add -1,d3
    bne p2e_row

    /* ------------------------------------------------------------------------
       Pass 2C: Wide Halation / Fresnel Bloom: blur_grid -> wide_grid
       1-pass [1 2 3 4 3 2 1]/16 for normal stocks, 2-pass for halStr >= 48.
       ------------------------------------------------------------------------ */
p2_wide_hal:
    mov (28,sp),d0
    btst 2,d0               /* bit 1 = has_hal */
    bne 1f
    jmp sp_render
1:
    mov blur_grid,a0
    mov wide_grid,a1
    mov (20,sp),d0
    mov (24,sp),d1
    call copy_grid,[d2,d3,a2,a3],20
    mov wide_grid,a0
    mov (20,sp),d0
    mov (24,sp),d1
    call spread7_inplace,[d2,d3,a2,a3],40
    mov (28,sp),d0
    btst 16,d0              /* bit 4 = wide_2pass */
    beq sp_render
    mov wide_grid,a0
    mov (20,sp),d0
    mov (24,sp),d1
    call spread7_inplace,[d2,d3,a2,a3],40

    /* ------------------------------------------------------------------------
       Pass 3: Fused 1-Word-I/O Full-Frame Pixel Loop
       Applies Split-Toning + Chroma->Luma + 2D Eberhard + 3-Ch Dye-Cloud Grain
       + Dual-Radius Halation/Bloom in ONE pass with 1 uncached word R + 1 W!
       ------------------------------------------------------------------------ */
sp_render:
    mov image,a2
    clr d0
    mov d0,(32,sp)          /* y = 0 */
sp_line:
    mov (8,sp),a0
    mov (a0),d0
    cmp 0,d0
    beq 1f
    jmp sp_cancel
1:
    mov (32,sp),d0
    mov d0,d1
    and 15,d0
    mov d0,(40,sp)          /* y & 15 */
    lsr 4,d1
    asl 8,d1                /* (y >> 4) * 256 */
    mov d1,d0
    add blur_grid,d0
    mov d0,(36,sp)          /* row_blur_ptr */
    add eb_grid,d1
    mov d1,(76,sp)          /* row_eb_ptr */
    mov (112,sp),d0
    add d0,d0               /* row_bytes = w * 2 */
    mov a2,d1
    add d1,d0
    mov d0,(44,sp)          /* row_end */

    /* Non-periodic strip phase dithering at tile boundaries (zero-mul incremental!) */
    mov (32,sp),d0
    mov d0,d1
    asl 8,d0
    lsr 6,d1
    mov 3936,d2
    mul d2,d1
    add d1,d0
    mov (48,sp),d1
    add d1,d0
    and 16352,d0
    mov d0,(52,sp)          /* tile_off (advances +32 per 16px span, +2912 on 128px wrap) */

    /* Vertical interpolation helpers (Q7 per pair step) */
    .macro sp_pair off,reg
    movbu (49152+\off,a0),\reg
    asl 16,\reg
    movbu (\off,a0),d0
    add d0,\reg
    .endm
    .macro sp_vert n,reg
    sp_pair \n,\reg
    sp_pair 256+\n,d1
    sub \reg,d1
    mov (40,sp),d0
    mul d0,d1
    asl 4,\reg
    add d1,\reg
    .endm
    .macro sp_eb_vert n,dst_slot
    movbu (\n,a0),d0
    mov d0,(100,sp)
    movbu (256+\n,a0),d1
    sub d0,d1
    mov (40,sp),d0
    mul d0,d1
    mov (100,sp),d0
    asl 4,d0
    add d1,d0
    mov d0,(\dst_slot,sp)
    .endm

    clr d2                  /* default hal_left = 0 */
    mov (28,sp),d0
    btst 2,d0               /* has_hal? */
    beq 1f
    mov (36,sp),a0
    sp_vert 0,d2
1:
    clr d0
    mov d0,(72,sp)          /* eb_left = 0 */
    mov (28,sp),d1
    btst 4,d1               /* has_eb? */
    beq sp_span
    mov (76,sp),a0
    sp_eb_vert 0,72

sp_span:
    /* Advance tile pointer with 128-px horizontal phase dither (ZERO mul!) */
    mov (52,sp),d0
    mov (16,sp),a1
    add d0,a1               /* a1 = tile pair ptr */
    add 32,d0
    btst 255,d0
    bne 1f
    add 2912,d0             /* +3168 - 256 on 128px boundary = exact phase dither */
    and 16352,d0
1:
    mov d0,(52,sp)

    /* Compute span_end = min(a2 + 32, row_end) */
    mov a2,d0
    add 32,d0
    mov (44,sp),d1
    cmp d1,d0
    bls 1f
    mov d1,d0
1:
    mov d0,(56,sp)          /* span_end */

    /* Eberhard horizontal span setup -> (104,sp) = eb_mid, (72,sp) = eb_right, (64,sp)/(68,sp) = eb_left/eb_right for sp_lit */
    clr d0
    mov d0,(104,sp)
    mov (28,sp),d1
    btst 4,d1
    beq sp_span_hal
    mov (76,sp),a0
    sp_eb_vert 1,104        /* (104,sp) = eb_right (Q4) */
    inc a0
    mov a0,(76,sp)
    mov (72,sp),d0          /* eb_left (Q4) */
    mov (104,sp),d1         /* eb_right (Q4) */
    mov d0,(64,sp)          /* save eb_left (Q4) for sp_lit_enter */
    mov d1,(68,sp)          /* save eb_right (Q4) for sp_lit_enter */
    mov d1,(72,sp)          /* next eb_left = eb_right */
    add d1,d0
    add 16,d0
    lsr 5,d0
    mov d0,(104,sp)         /* (104,sp) = eb_mid (integer!) */

sp_span_hal:
    mov (12,sp),a3          /* a3 = params_slot (invariant across span!) */
    clr d3
    mov d3,(60,sp)          /* default hal_right = 0 */
    mov (28,sp),d0
    btst 2,d0               /* has_hal? */
    beq sp_unlit_enter

    /* Fast zero-halation bypass: check all 4 right-edge corners before any multiply! */
    mov (36,sp),a0
    movbu (1,a0),d0
    movbu (257,a0),d1
    or d1,d0
    movbu (49153,a0),d1
    or d1,d0
    movbu (49409,a0),d1
    or d1,d0
    bne sp_hal_interp
    inc a0
    mov a0,(36,sp)
    cmp 0,d2                /* left edge ALSO zero? -> skip all halation work! */
    beq sp_unlit_enter
    /* Left edge non-zero, right edge zero: hal_right = 0, hal_step = -hal_left */
    clr d3
    sub d2,d3
    asl 3,d2
    add 0x00400040,d2
    bra sp_hal_check_min

sp_hal_interp:
    sp_vert 1,d3
    inc a0
    mov a0,(36,sp)
    mov d3,(60,sp)
    sub d2,d3               /* hal_step per pair (8 pairs/span) */
    asl 3,d2
    add 0x00400040,d2       /* Q7 rounding */

sp_hal_check_min:
    /* Fast check: if max(blur_l, wide_l, blur_r, wide_r) < hal_min_idx -> 0 halation effect! */
    movbu (11,a3),d1        /* hal_min_idx */
    mov d2,d0
    lsr 7,d0
    extbu d0
    cmp d1,d0
    bcc sp_hal_check_flat
    mov d2,d0
    lsr 23,d0
    cmp d1,d0
    bcc sp_hal_check_flat
    mov (60,sp),d0
    lsr 4,d0
    extbu d0
    cmp d1,d0
    bcc sp_hal_check_flat
    mov (60,sp),d0
    lsr 20,d0
    cmp d1,d0
    bcs sp_unlit_enter

sp_hal_check_flat:
    /* If halation is strictly flat across this 16px span (blur_r == blur_l && wide_r == wide_l,
       e.g., uniform bright sky or sunlit wall), compute halation ONCE for the span and run the
       fast sp_unlit inner loop with halation folded into clamp pointers! */
    mov d2,d0
    lsr 7,d0
    extbu d0
    mov (60,sp),d1
    lsr 4,d1
    extbu d1
    cmp d0,d1
    bne sp_lit_enter
    mov d2,d0
    lsr 23,d0
    mov (60,sp),d1
    lsr 20,d1
    cmp d0,d1
    bne sp_lit_enter

    /* Flat-halation span: compute h_y_raw, h_cb, h_cr ONCE and run fast sp_unlit_flat! */
    mov (104,sp),d0
    mov d0,(64,sp)          /* save eb_mid in (64,sp) (sp_unlit reads eb_mid from (64,sp)!) */
    mov d2,d0
    lsr 7,d0
    extbu d0
    asl2 d0
    mov a3,a0
    add d0,a0
    mov (16,a0),d0
    mov d0,(104,sp)         /* (104)=near_y, (106)=near_cb, (107)=near_cr */
    mov d2,d1
    lsr 23,d1
    mov d1,(108,sp)         /* w_idx */
    asl2 d1
    mov a3,a0
    add d1,a0
    movbu (17,a0),d1        /* wide_y */
    movbu (104,sp),d0       /* near_y */
    add d1,d0
    mov d0,(100,sp)         /* (100,sp) = flat h_y_raw */
    /* Pack flat h_cb -> (104,sp), h_cr -> (108,sp) including wide_cb/cr if cinema stock */
    movbu (106,sp),d0
    extb d0
    movbu (107,sp),d3
    extb d3
    mov (28,sp),d1
    btst 16,d1
    beq 1f
    mov (108,sp),d1
    add d1,d1
    mov a3,a0
    add d1,a0
    movbu (1040,a0),d1
    extb d1
    add d1,d0
    movbu (1041,a0),d1
    extb d1
    add d1,d3
1:
    mov d0,(104,sp)         /* flat h_cb */
    mov d3,(108,sp)         /* flat h_cr */
    add 1552,a3             /* a3 = &eb_self[0] */
    bra sp_flat_loop

    /* ------------------------------------------------------------------------
       HOT LOOP A: sp_unlit (16-pixel / 8-pair span header ONCE, 4-pair unrolled
       straight-line body with ZERO taken branches on 97%+ of pixels!)
       a3 = params_slot + 1552: +0=eb_self, +256=split_cb, +512=split_cr, +768=dy_cb, +1024=dy_cr.
       Tile layout (a1): [gY0+64, gCb+64, gCr+64, gY1+64].
       (64,sp) = eb_mid (integer), (100,sp) = flat h_y_raw, (104,sp) = flat h_cb, (108,sp) = flat h_cr.
       ------------------------------------------------------------------------ */
sp_unlit_enter:
    add 1552,a3             /* a3 = &eb_self[0] for direct movbu (d1,a3) */
    clr d0
    mov d0,(100,sp)         /* flat h_y_raw = 0 (for sp_u_rare) */
    mov (a2),d0
    mov d0,(80,sp)

    /* Fast pure-unlit 16-pixel header (zero flat-hal loads/adds!) */
    mov a3,a0
    add 768,a0              /* dy_cb */
    movbu (81,sp),d1
    movbu (d1,a0),d2
    extb d2
    movbu (83,sp),d1
    add 256,d1
    movbu (d1,a0),d1        /* dy_cr */
    extb d1
    add d1,d2
    mov (104,sp),d0         /* eb_mid */
    sub d0,d2
    add clamp_zero-64,d2
    mov d2,(96,sp)          /* a_clamp_y */

    movbu (80,sp),d1        /* Y0 */
    mov a3,a0
    add 256,a0              /* split_cb */
    movbu (d1,a0),d0
    extb d0
    add clamp_zero-64,d0
    mov d0,(84,sp)          /* a_clamp_cb */
    add 256,a0              /* split_cr */
    movbu (d1,a0),d0
    extb d0
    add clamp_zero-64,d0
    mov d0,(88,sp)          /* a_clamp_cr */
    add d1,d1
    mov env_tier,a0
    movhu (d1,a0),d0
    add env_scale_lut,d0
    mov d0,(92,sp)          /* env_row */
    bra sp_unlit_p0

sp_flat_loop:
sp_unlit:
    mov (a2),d0
    mov d0,(80,sp)

    /* Shared 16-pixel low-freq terms ONCE per span: d2 = dy_cb + dy_cr - eb_mid + flat_dY_hal */
    mov a3,a0
    add 768,a0              /* dy_cb */
    movbu (81,sp),d1
    movbu (d1,a0),d2
    extb d2
    movbu (83,sp),d1
    add 256,d1
    movbu (d1,a0),d1        /* dy_cr */
    extb d1
    add d1,d2
    mov (64,sp),d0          /* eb_mid */
    sub d0,d2

    /* Add flat halation luma (0 in pure unlit; attenuated by hal_env[Y0] when Y0 >= 208) */
    movbu (80,sp),d1        /* Y0 */
    mov (100,sp),d0         /* flat h_y_raw */
    cmp 0,d0
    beq 1f
    cmp 208,d1
    bcs 2f
    mov hal_env,a0
    movbu (d1,a0),d3
    mul d3,d0
    add 64,d0
    asr 7,d0
2:
    add d0,d2
1:
    add clamp_zero-64,d2
    mov d2,(96,sp)          /* a_clamp_y = clamp_zero - 64 + dY_span */

    /* Shared a_clamp_cb, a_clamp_cr, env_row ONCE per 16-pixel span! */
    mov a3,a0
    add 256,a0              /* split_cb */
    movbu (d1,a0),d0
    extb d0
    mov (104,sp),d3
    add d3,d0
    add clamp_zero-64,d0
    mov d0,(84,sp)          /* a_clamp_cb (cancels +64 env(gCb) bias!) */
    add 256,a0              /* split_cr */
    movbu (d1,a0),d0
    extb d0
    mov (108,sp),d3
    add d3,d0
    add clamp_zero-64,d0
    mov d0,(88,sp)          /* a_clamp_cr (cancels +64 env(gCr) bias!) */
    add d1,d1
    mov env_tier,a0
    movhu (d1,a0),d0
    add env_scale_lut,d0
    mov d0,(92,sp)          /* env_row */

    .macro sp_u_pair idx
    .if \idx > 0
    mov (4*\idx,a2),d0
    mov d0,(80,sp)
    .endif
    mov (92,sp),a0
    movbu (4*\idx,a1),d0
    movbu (d0,a0),d0        /* env(gY0) + 64 */
    movbu (4*\idx+3,a1),d3
    movbu (d3,a0),d3        /* env(gY1) + 64 */

    movbu (80,sp),d2        /* d2 = Y0_orig */
    movbu (d2,a3),d1        /* eb_self[Y0] shared across adjacent Y0,Y1 pair! */
    add d1,d0
    add d2,d0
    add d1,d3
    movbu (82,sp),d1        /* Y1 */
    add d1,d3

    /* Clamp Y0 & Y1 with a_clamp_y = clamp_zero - 64 + dY_span */
    mov (96,sp),a0
    movbu (d0,a0),d0
    movbu (d3,a0),d3
    movbu d0,(80,sp)
    movbu d3,(82,sp)

    /* Single branch for 16 <= Y0_orig <= 247 (97%+ NOT TAKEN -> ZERO branch flush!) */
    add -16,d2
    cmp 232,d2
    bcc .Lu_rare\idx

    /* Scale gCb & gCr through smooth LookLab density envelope (+64 biased, zero extb!) */
    mov (92,sp),a0
    movbu (4*\idx+1,a1),d0
    movbu (d0,a0),d0
    movbu (4*\idx+2,a1),d3
    movbu (d3,a0),d3

    /* Cb_new & Cr_new straight-line (falls right through to store!) */
    mov (84,sp),a0
    movbu (81,sp),d1
    add d1,d0
    movbu (d0,a0),d0
    movbu d0,(81,sp)

    mov (88,sp),a0
    movbu (83,sp),d1
    add d1,d3
    movbu (d3,a0),d3
    movbu d3,(83,sp)
.Lu_st\idx:
    mov (80,sp),d0
    mov d0,(4*\idx,a2)      /* 1 uncached word write! */
    .endm

    bra sp_unlit_p0
sp_unlit_pairs:
    mov (a2),d0
    mov d0,(80,sp)
sp_unlit_p0:
    sp_u_pair 0
    sp_u_pair 1
    sp_u_pair 2
    sp_u_pair 3
    add 16,a1
    add 16,a2
    mov (56,sp),d1
    cmp d1,a2
    bne sp_unlit_pairs
    jmp sp_end_span

    /* Out-of-line cold stubs for Y0_orig < 16 or >= 248 (keeps hot path 100% branch-free!) */
    .irp idx,0,1,2,3
.Lu_rare\idx:
    call sp_u_rare,[],4
    jmp .Lu_st\idx
    .endr

sp_u_rare:
    cmp 240,d2              /* white core (Y0_orig >= 248 -> d2 in 232..239)? */
    bcs 1f
    mov (104,sp),d0         /* caller (100,sp) = flat h_y_raw */
    cmp 0,d0
    beq 1f
    mov (88,sp),a0          /* caller (84,sp) = a_clamp_cb */
    movbu (85,sp),d0        /* caller (81,sp) = Cb */
    add 64,d0
    movbu (d0,a0),d0
    movbu d0,(85,sp)
    mov (92,sp),a0          /* caller (88,sp) = a_clamp_cr */
    movbu (87,sp),d0        /* caller (83,sp) = Cr */
    add 64,d0
    movbu (d0,a0),d0
    movbu d0,(87,sp)
1:
    ret [],4

    /* ------------------------------------------------------------------------
       HOT LOOP B: sp_lit (4-pair shared chroma-Y/split/env, exact per-pair
       isotropic H/V halation, d3 freed by parking hal_step at (100,sp)!)
       d2 = packed (wide<<16 | blur) Q7, (100,sp) = packed hal_step per pair
       ------------------------------------------------------------------------ */
sp_lit_enter:
    mov d3,(100,sp)         /* park hal_step so d3 is FREE inside sp_l_pair! */
    /* Convert saved (eb_left, eb_right) Q4 -> (eb_cur Q7, eb_step) only on lit gradient spans */
    clr d0
    mov (28,sp),d1
    btst 4,d1
    beq 1f
    mov (64,sp),d0          /* eb_left (Q4) */
    mov (68,sp),d1          /* eb_right (Q4) */
    sub d0,d1               /* eb_step */
    asl 3,d0
    add 64,d0               /* eb_cur (Q7) */
    bra 2f
1:
    clr d1
2:
    mov d0,(64,sp)
    mov d1,(68,sp)
sp_lit:
    mov (a2),d0
    mov d0,(80,sp)

    /* Shared 8-pixel dy_cb + dy_cr - eb_bg -> (96,sp), a_clamp_cb -> (84,sp), a_clamp_cr -> (88,sp), env_row -> (92,sp) */
    mov d2,(108,sp)         /* temp save d2 */
    mov a3,a0
    add 2320,a0
    movbu (81,sp),d1
    movbu (d1,a0),d2
    extb d2
    movbu (83,sp),d1
    add 256,d1
    movbu (d1,a0),d1
    extb d1
    add d1,d2
    mov (64,sp),d0
    mov (68,sp),d1
    asl2 d1                 /* 4 * eb_step per 8 pixels */
    add d0,d1
    mov d1,(64,sp)
    asr 7,d0
    sub d0,d2
    mov d2,(96,sp)

    movbu (80,sp),d1
    mov a3,a0
    add 1808,a0
    movbu (d1,a0),d0
    extb d0
    add clamp_zero-64,d0
    mov d0,(84,sp)          /* a_clamp_cb (cancels +64 env(gCb) bias!) */
    add 256,a0
    movbu (d1,a0),d0
    extb d0
    add clamp_zero-64,d0
    mov d0,(88,sp)          /* a_clamp_cr (cancels +64 env(gCr) bias!) */
    add d1,d1
    mov env_tier,a0
    movhu (d1,a0),d0
    add env_scale_lut,d0
    mov d0,(92,sp)          /* env_row */
    mov (108,sp),d2         /* restore halation d2 */

    .macro sp_l_pair first
    .if !\first
    mov (a2),d0
    mov d0,(80,sp)
    .endif
    /* Single word load of hal_near[b_idx] -> (104..107,sp) = [near_y, _, near_cb, near_cr] */
    mov d2,d0
    lsr 7,d0
    extbu d0
    asl2 d0
    mov a3,a0
    add d0,a0
    mov (16,a0),d0
    mov d0,(104,sp)
    mov d2,d1
    lsr 23,d1
    mov d1,(108,sp)         /* w_idx */
    asl2 d1
    mov a3,a0
    add d1,a0
    movbu (17,a0),d1        /* wide_y[w_idx] */
    movbu (104,sp),d0       /* near_y[b_idx] */
    add d1,d0               /* h_y_raw */

    /* Skip hal_env multiply when Y0 < 208 (hal_env == 128 -> 1.0x)! */
    movbu (80,sp),d1
    cmp 208,d1
    bcs 1f
    mov hal_env,a0
    movbu (d1,a0),d1
    mul d1,d0
    add 64,d0
    asr 7,d0
1:
    mov (96,sp),d1
    add d1,d0
    movhu d0,(104,sp)       /* signed 16-bit dY_total in (104..105,sp); (106)=near_cb, (107)=near_cr intact! */

    /* Fetch gY0+64 -> d0, gY1+64 -> d3 in ONE env_row load (unsigned, zero extb!) */
    mov (92,sp),a0
    movbu (0,a1),d0
    movbu (d0,a0),d0        /* gY0 + 64 */
    movbu (3,a1),d3
    movbu (d3,a0),d3        /* gY1 + 64 */

    /* Compute Y1_sum & Y0_sum with ONE eb_self base load! */
    mov a3,a0
    add 1552,a0
    movbu (82,sp),d1
    add d1,d3
    movbu (d1,a0),d1
    add d1,d3
    movbu (80,sp),d1
    add d1,d0
    movbu (d1,a0),d1
    add d1,d0
    movhu (104,sp),d1
    exth d1                 /* dY_total */
    add d1,d3
    add d1,d0

    /* Clamp Y0 & Y1 with clamp_zero - 64 (cancels +64 grain bias!) */
    mov clamp_zero-64,a0
    movbu (d0,a0),d0
    movbu (d3,a0),d3
    movbu (80,sp),d1        /* Y0_orig for white-core & black guard */
    movbu d0,(80,sp)
    movbu d3,(82,sp)

    cmp 248,d1
    bcc 9f

    /* Load near_cb -> d0, near_cr -> d3; add env(gCb/gCr)+64 unless Y0_orig < 16 */
    movbu (106,sp),d0
    extb d0
    movbu (107,sp),d3
    extb d3
    cmp 16,d1
    bcc 1f
    add 64,d0               /* cancel -64 clamp bias when skipping chroma grain on black */
    add 64,d3
    bra 2f
1:
    mov (92,sp),a0
    movbu (1,a1),d1
    movbu (d1,a0),d1        /* env(gCb) + 64 */
    add d1,d0
    movbu (2,a1),d1
    movbu (d1,a0),d1        /* env(gCr) + 64 */
    add d1,d3
2:
    /* Single cinema-stock check for wide_cb & wide_cr (skipped on 17/19 rolls!) */
    mov (28,sp),d1
    btst 16,d1
    beq 3f
    mov (108,sp),d1
    add d1,d1
    mov a3,a0
    add d1,a0
    movbu (1040,a0),d1      /* wide_cb */
    extb d1
    add d1,d0
    movbu (1041,a0),d1      /* wide_cr */
    extb d1
    add d1,d3
3:
    /* Cb_new = (clamp_zero + split_cb)[Cb + d0] */
    mov (84,sp),a0
    movbu (81,sp),d1
    add d1,d0
    movbu (d0,a0),d0
    movbu d0,(81,sp)

    /* Cr_new = (clamp_zero + split_cr)[Cr + d3] */
    mov (88,sp),a0
    movbu (83,sp),d1
    add d1,d3
    movbu (d3,a0),d3
    movbu d3,(83,sp)
9:
    mov (80,sp),d0
    mov d0,(a2)
    inc4 a1
    inc4 a2
    mov (100,sp),d1
    add d1,d2
    .endm

    sp_l_pair 1
    sp_l_pair 0
    mov (56,sp),d1
    cmp d1,a2
    beq sp_end_span
    sp_l_pair 0
    sp_l_pair 0
    mov (56,sp),d1
    cmp d1,a2
    beq sp_end_span
    jmp sp_lit

sp_end_span:
    mov (60,sp),d2
    mov (44,sp),d1
    cmp d1,a2
    beq sp_end_line
    jmp sp_span

sp_end_line:
    mov (32,sp),d0
    inc d0
    mov d0,(32,sp)
    mov (4,sp),d1
    cmp d1,d0
    beq sp_done
    jmp sp_line

sp_done:
    clr d0
    add 56,sp
    ret [d2,d3,a2,a3],80

/* ============================================================================
   Grid Helpers (all operating on 256-stride grids in cached RAM, using line_buf)
   ============================================================================ */

/* copy_grid(a0=src, a1=dst, d0=gw, d1=gh) */
copy_grid:
    mov d0,d2
cg_row:
    mov d2,d3
cg_col:
    movbu (a0),d0
    movbu d0,(a1)
    inc a0
    inc a1
    add -1,d3
    bne cg_col
    add 256,a0
    add 256,a1
    sub d2,a0
    sub d2,a1
    add -1,d1
    bne cg_row
    ret [d2,d3,a2,a3],20

/* blur121_inplace(a0=grid, d0=gw, d1=gh): separable [1 2 1]/4 H then V via line_buf */
blur121_inplace:
    mov a0,(0,sp)
    mov d0,(4,sp)           /* gw */
    mov d1,(8,sp)           /* gh */
    /* Horizontal pass */
    mov d1,d3
b121_hrow:
    mov (4,sp),d2           /* gw */
    mov a0,a2               /* row start */
    mov a0,a3
    add d2,a3
    add -1,a3               /* row end (last valid elem) */
    mov line_buf,a1
    mov a2,a0
b121_hcol:
    movbu (a0),d0
    add d0,d0
    add 2,d0
    /* left neighbor */
    cmp a2,a0
    bne 1f
    movbu (a2),d1
    bra 2f
1:
    movbu (-1,a0),d1
2:
    add d1,d0
    /* right neighbor */
    cmp a3,a0
    bne 3f
    movbu (a3),d1
    bra 4f
3:
    movbu (1,a0),d1
4:
    add d1,d0
    lsr 2,d0
    movbu d0,(a1)
    inc a0
    inc a1
    add -1,d2
    bne b121_hcol
    /* Write row back from line_buf */
    mov line_buf,a1
    mov a2,a0
    mov (4,sp),d2
b121_hcopy:
    movbu (a1),d0
    movbu d0,(a0)
    inc a1
    inc a0
    add -1,d2
    bne b121_hcopy
    mov a2,a0
    add 256,a0
    add -1,d3
    bne b121_hrow

    /* Vertical pass */
    mov (0,sp),a0
    mov (4,sp),d3           /* gw columns */
b121_vcol:
    mov (8,sp),d2           /* gh */
    mov a0,a2               /* col top */
    mov d2,d0
    add -1,d0
    asl 8,d0
    mov a2,a3
    add d0,a3               /* col bottom */
    mov line_buf,a1
    mov a2,a0
b121_vrow:
    movbu (a0),d0
    add d0,d0
    add 2,d0
    cmp a2,a0
    bne 1f
    movbu (a2),d1
    bra 2f
1:
    movbu (-256,a0),d1
2:
    add d1,d0
    cmp a3,a0
    bne 3f
    movbu (a3),d1
    bra 4f
3:
    movbu (256,a0),d1
4:
    add d1,d0
    lsr 2,d0
    movbu d0,(a1)
    add 256,a0
    inc a1
    add -1,d2
    bne b121_vrow
    mov line_buf,a1
    mov a2,a0
    mov (8,sp),d2
b121_vcopy:
    movbu (a1),d0
    movbu d0,(a0)
    inc a1
    add 256,a0
    add -1,d2
    bne b121_vcopy
    mov a2,a0
    inc a0
    add -1,d3
    bne b121_vcol
    ret [d2,d3,a2,a3],32

/* spread7_inplace(a0=grid, d0=gw, d1=gh): separable [1 2 3 4 3 2 1]/16 H then V via line_buf */
spread7_inplace:
    mov a0,(0,sp)
    mov d0,(4,sp)
    mov d1,(8,sp)

    .macro spread_axis step,outer_slot,inner_slot,lane_inc
    mov (\outer_slot,sp),d3
    mov (0,sp),a0
.Lsa_out\@:
    mov a0,(12,sp)          /* lane start */
    mov (\inner_slot,sp),d0
    add -1,d0
    .if \step == 256
    asl 8,d0
    .endif
    mov a0,a1
    add d0,a1               /* a1 = lane last valid ptr */
    mov line_buf,a3
    mov a0,a2               /* a2 = cursor */
.Lsa_in\@:
    movbu (a2),d0
    asl2 d0
    add 8,d0
    mov a2,(16,sp)
    .irp sh,-3,-2,-1,1,2,3
    mov a2,d2
    add \sh*\step,d2
    .if \sh < 0
    cmp d2,a0
    bls 1f
    mov a0,d2
    .else
    cmp d2,a1
    bcc 1f
    mov a1,d2
    .endif
1:
    mov d2,a2
    movbu (a2),d1
    mov (16,sp),a2
    add d1,d0
    .if (\sh > -3) && (\sh < 3)
    add d1,d0
    .endif
    .if (\sh > -2) && (\sh < 2)
    add d1,d0
    .endif
    .endr
    lsr 4,d0
    movbu d0,(a3)
    inc a3
    cmp a1,a2
    beq 1f
    add \step,a2
    jmp .Lsa_in\@
1:
    mov line_buf,a3
    mov (12,sp),a2
    mov (\inner_slot,sp),d2
.Lsa_cp\@:
    movbu (a3),d0
    movbu d0,(a2)
    inc a3
    add \step,a2
    add -1,d2
    bne .Lsa_cp\@
    mov (12,sp),a0
    add \lane_inc,a0
    add -1,d3
    beq 1f
    jmp .Lsa_out\@
1:
    .endm

    spread_axis 1,8,4,256
    spread_axis 256,4,8,1
    ret [d2,d3,a2,a3],40

/* ============================================================================
   film_setup_body(d0=slot 0..5, a0=verified OM4H)
   Builds per-slot v2 tables in cached RAM:
     - tiles[slot]  (16 KB): 3-channel C/M/Y dye-cloud grain [gY0, gCb, gCr, gY1] biased +64
     - params[slot] (4 KB):  soft-knee halation ramps, wide cinema halo chroma,
                             split_cb/cr[256], dy_cb/cr[256], eb_self[256]
   ============================================================================ */
gold_name:
    .asciz "Gold 200"

film_setup_body:
    /* Check if any spatial feature is active (halStr | ebEdge | ebMacro | grain) */
    movbu (42,a0),d1        /* halStr */
    movbu (40,a0),d2        /* ebEdge */
    or d2,d1
    movbu (41,a0),d2        /* ebMacro */
    or d2,d1
    cmp 0,d1
    bne fs_active
    movhu (18,a0),d1        /* grain_q10 (also active on ART5 now that stock Grainy Film is bypassed!) */
    cmp 0,d1
    bne fs_active
fs_ret_early:
    ret [d2,d3,a2,a3],20

fs_active:
    add -56,sp
    mov d0,(0,sp)           /* slot */
    mov a0,(4,sp)           /* om4h */
    mov d0,d3
    asl 12,d0
    mov params,a3
    add d0,a3
    mov a3,(8,sp)           /* params_slot */
    asl2 d0
    mov tiles,a2
    add d0,a2
    mov a2,(12,sp)          /* tiles_slot */

    /* Header fields: LUT1-calibrated halThr, grainPhase=0, flags, ebEdge, ebMacro, ebSum.
       On E-P1, stocks with compressed white ceilings (e.g. CineStill 800T LUT1[255]=207 < halThr=211)
       would never trigger halation unless halThr is mapped through LUT1[halThr]>>2 and the ramp
       gain compensates for the compressed highlight span (white_ceil - eff_thr) at load time! */
    movbu (43,a0),d0        /* raw halThr */
    mov 64,d1               /* default hal_gain_q6 = 64 (1.0x) */
    cmp 0,d0
    beq 9f
    mov d0,d2
    add d2,d2
    mov lut_curve,a1
    movhu (d2,a1),d2        /* LUT1[raw_thr] (0..1023) */
    lsr 2,d2
    cmp d0,d2
    bcc 7f
    mov d2,d0               /* eff_thr = min(raw_thr, LUT1[raw_thr] >> 2) */
7:
    /* Apply highlight-span gain normalization to cinema/strong-halation stocks (halStr >= 48)
       so CineStill 800T (LUT1[255]=207) & Eterna (LUT1[255]=214) fire full crimson halation! */
    movbu (42,a0),d2        /* halStr */
    cmp 48,d2
    bcs 9f
    movhu (510,a1),d1       /* LUT1[255] (0..1023) */
    lsr 2,d1                /* white_ceil (0..255) */
    sub d0,d1               /* span = white_ceil - eff_thr */
    cmp 16,d1
    bge 8f
    mov 16,d1
8:
    mov d0,(4,a3)
    mov 5760,d0             /* 90 * 64 (Q6 gain so small night point-lights fire vivid crimson halation!) */
    clr d2
    mov d2,mdr
    divu d1,d0
    cmp 64,d0
    bcc 10f
    mov 64,d0
10:
    cmp 288,d0
    bls 11f
    mov 288,d0
11:
    mov d0,d1
    mov (4,a3),d0
9:
    mov d0,(4,a3)           /* eff halThr */
    mov d1,(32,sp)          /* hal_gain_q6 (64..192) for fs_hal_loop */
    clr d0
    mov d0,(8,a3)           /* grainPhase */

    clr d2                  /* flags */
    cmp 4,d3
    bne 1f
    or 8,d2                 /* bit 3 = is_mono (ART5 monochrome ISP slot) */
1:
    movhu (18,a0),d0
    cmp 0,d0
    beq 2f
    or 1,d2                 /* bit 0 = has_grain */
2:
    movbu (42,a0),d0        /* halStr */
    cmp 0,d0
    beq 3f
    or 2,d2                 /* bit 1 = has_hal */
    cmp 48,d0
    bcs 3f
    or 16,d2                /* bit 4 = wide_2pass */
3:
    movbu (40,a0),d0        /* ebEdge */
    cmp 16,d0
    bls 4f
    mov 16,d0
4:
    movbu d0,(13,a3)
    movbu (41,a0),d1        /* ebMacro */
    cmp 16,d1
    bls 5f
    mov 16,d1
5:
    movbu d1,(14,a3)
    add d1,d0               /* ebSum (0..32) */
    movbu d0,(15,a3)
    cmp 0,d0
    beq 6f
    or 4,d2                 /* bit 2 = has_eb */
6:
    movbu d2,(12,a3)
    mov d2,(16,sp)          /* save flags */

    /* Build 1-byte contiguous eb_self[256] at +1552 and zero split_cb/cr at +1808/+2064 */
    mov d0,d2               /* ebSum */
    mov a3,a1
    add 1552,a1
    clr d3
fs_ebself:
    mov d3,d0
    mul d2,d0
    add 128,d0
    lsr 8,d0
    movbu d0,(0,a1)         /* eb_self[y] */
    clr d0
    movbu d0,(256,a1)       /* split_cb[y] = 0 */
    movbu d0,(512,a1)       /* split_cr[y] = 0 */
    inc a1
    inc d3
    cmp 256,d3
    bne fs_ebself

    /* ------------------------------------------------------------------------
       1. Pack 3-channel C/M/Y dye-cloud grain tile: [gY0, gCb, gCr, gY1] + 64
       ------------------------------------------------------------------------ */
    mov (12,sp),a2          /* tiles_slot */
    mov (16,sp),d0
    btst 1,d0               /* has_grain? */
    bne fs_pack_grain
    mov 4096,d1
    mov 0x40404040,d0
fs_flat_tile:
    mov d0,(a2)
    inc4 a2
    add -1,d1
    bne fs_flat_tile
    bra fs_gold_check

fs_pack_grain:
    mov (4,sp),a1
    add 1984,a1             /* OM4H grain tile (16,384 B) */
    mov 16384,d1
fs_grain_byte:
    movbu (a1),d0
    extb d0
    cmp -64,d0
    bge 1f
    mov -64,d0
1:
    cmp 63,d0
    ble 2f
    mov 63,d0
2:
    add 64,d0
    movbu d0,(a2)
    inc a1
    inc a2
    add -1,d1
    bne fs_grain_byte
    /* On monochrome ART5 (is_mono bit 3), zero chroma grain (gCb=gCr=+64 bias) so B&W stays 100% neutral! */
    mov (16,sp),d0
    btst 8,d0
    beq fs_gold_check
    mov (12,sp),a2
    mov 4096,d1
    mov 64,d0
fs_mono_tile:
    movbu d0,(1,a2)
    movbu d0,(2,a2)
    inc4 a2
    add -1,d1
    bne fs_mono_tile

    /* ------------------------------------------------------------------------
       2. Check "Gold 200" roll name for warm blue-suppression boost
       ------------------------------------------------------------------------ */
fs_gold_check:
    mov roll_name,a1
    mov gold_name,a2
    clr d0
fs_gcmp:
    movbu (d0,a1),d1
    movbu (d0,a2),d2
    cmp d1,d2
    bne fs_not_gold
    inc d0
    cmp 9,d0
    bne fs_gcmp
    mov 1,d0
    bra 1f
fs_not_gold:
    clr d0
1:
    mov d0,(20,sp)          /* is_gold */

    /* ------------------------------------------------------------------------
       3. Uncapped Soft-Knee Halation & Wide Bloom Ramps (params+16 & params+1040)
       ------------------------------------------------------------------------ */
    mov (4,sp),a0           /* om4h */
    mov (8,sp),a3           /* params_slot */
    clr d2                  /* i = 0..255 */
fs_hal_loop:
    mov a3,a2
    mov d2,d0
    asl2 d0
    add d0,a2               /* a2 = params + 4*i */
    mov a3,a1
    mov d2,d0
    add d0,d0
    add d0,a1               /* a1 = params + 2*i */

    movbu (42,a0),d1        /* halStr */
    cmp 0,d1
    bne fs_hal_nz
    clr d0
    mov d0,(16,a2)
    movhu d0,(1040,a1)
    jmp fs_hal_next

fs_hal_nz:
    /* Scale i by LUT1 highlight-span gain_q6 (no hard 255 cap: let the smooth soft-knee roll off!) */
    mov (32,sp),d0
    mul d2,d0
    add 32,d0
    lsr 6,d0
    mov d0,(36,sp)          /* i_eff (uncapped -> strictly monotonic soft-knee!) */
    /* x = (i_eff * halStr + 128) >> 8; calibrated near edge glow + restrained wide bloom */
    mul d1,d0
    add 128,d0
    lsr 8,d0
    mov d0,(24,sp)          /* x */
    /* near_y = (x * 24) / (x + 26) */
    mov 24,d1
    mul d1,d0
    mov (24,sp),d1
    add 26,d1
    clr d3
    mov d3,mdr
    divu d1,d0
    movbu d0,(16,a2)
    /* wide_y = (x * 24) / (x + 22) */
    mov (24,sp),d0
    mov 24,d1
    mul d1,d0
    mov (24,sp),d1
    add 22,d1
    clr d3
    mov d3,mdr
    divu d1,d0
    movbu d0,(17,a2)

    /* Chroma halation: zero on monochrome */
    mov (16,sp),d0
    btst 8,d0
    beq fs_hal_col
    clr d0
    movbu d0,(18,a2)
    movbu d0,(19,a2)
    movhu d0,(1040,a1)
    jmp fs_hal_next

fs_hal_col:
    .macro fs_soft_c src_off,lim,dbl_gold,near_off,wide_off
    movbu (\src_off,a0),d0
    extb d0
    .if \dbl_gold
    mov (20,sp),d1
    cmp 0,d1
    beq 1f
    add d0,d0
1:
    .endif
    clr d3                  /* sign = 0 */
    cmp 0,d0
    bge 2f
    mov 1,d3                /* negative */
    clr d1
    sub d0,d1
    mov d1,d0
2:
    mov (36,sp),d1          /* i_eff (0..255) */
    mul d1,d0               /* abs_c * i_eff */
    add 64,d0
    lsr 7,d0                /* x = (abs_c * i + 64) >> 7 */
    mov d0,(24,sp)
    mov \lim,d1
    mul d1,d0
    mov (24,sp),d1
    add \lim,d1
    mov d3,(28,sp)          /* save sign */
    clr d3
    mov d3,mdr
    divu d1,d0
    mov (28,sp),d3
    cmp 0,d3
    beq 3f
    clr d1
    sub d0,d1
    mov d1,d0
3:
    movbu d0,(\near_off,a2)
    mov (16,sp),d1
    btst 16,d1              /* wide_2pass (cinema stock)? */
    bne 4f
    clr d0
    bra 5f
4:
    /* wide = (near * 3) >> 3 */
    mov 3,d1
    mul d1,d0
    asr 3,d0
5:
    movbu d0,(\wide_off,a1)
    .endm

    fs_soft_c 45,32,1,18,1040
    fs_soft_c 44,56,0,19,1041

fs_hal_next:
    inc d2
    cmp 256,d2
    beq fs_hal_min
    jmp fs_hal_loop

    /* Find smallest non-zero halation index (1..255) -> byte (11,a3) so sp_span skips zero-effect tails! */
fs_hal_min:
    mov (8,sp),a3
    mov 1,d2
1:
    mov d2,d0
    asl2 d0
    mov a3,a0
    add d0,a0
    mov (16,a0),d0          /* near_y|wide_y|near_cb|near_cr */
    cmp 0,d0
    bne 2f
    mov d2,d0
    add d0,d0
    mov a3,a0
    add d0,a0
    movhu (1040,a0),d0      /* wide_cb|wide_cr */
    cmp 0,d0
    bne 2f
    inc d2
    cmp 255,d2
    bne 1b
2:
    movbu d2,(11,a3)

    /* ------------------------------------------------------------------------
       4. Chroma->Luma Optical Density Tables (dy_cb at +2576, dy_cr at +2832)
       ------------------------------------------------------------------------ */
fs_dy_tabs:
    mov (8,sp),a3
    mov (16,sp),d0
    btst 8,d0               /* is_mono? */
    beq fs_dy_color
    /* Zero dy_cb and dy_cr (512 B at +2320..+2831); split_cb/cr already 0 at +1808/+2064 */
    mov a3,a1
    add 2320,a1
    mov 128,d1
    clr d0
fs_zero_mono:
    mov d0,(a1)
    inc4 a1
    add -1,d1
    bne fs_zero_mono
    jmp fs_finish

fs_dy_color:
    /* dy_cb[v] = clamp(((cb_tab[v].0 - cb_tab[128].0) * 166) >> 8, -24, 24) */
    .macro fs_build_dy tab_off,dst_off
    mov (4,sp),a0
    add \tab_off,a0
    movbu (512,a0),d3       /* base = tab[128].0 */
    extb d3
    mov (8,sp),a1
    add \dst_off,a1
    mov 256,d2
1:
    movbu (a0),d0
    extb d0
    sub d3,d0
    mov 166,d1
    mul d1,d0
    asr 8,d0
    cmp -24,d0
    bge 2f
    mov -24,d0
2:
    cmp 24,d0
    ble 3f
    mov 24,d0
3:
    movbu d0,(a1)
    inc4 a0
    inc a1
    add -1,d2
    bne 1b
    .endm

    fs_build_dy 18368,2320
    fs_build_dy 19392,2576

    /* ------------------------------------------------------------------------
       5. Luminance-Dependent Neutral Split-Toning (split_cb/cr at params+1552)
       Evaluates all 319 OM4H neutral knots (0, 257..319, 1..255) into line_buf,
       enforces monotonic Y, interpolates linearly across Y=0..255, and applies
       split_taper[Y] so pure black and clipped white stay neutral.
       ------------------------------------------------------------------------ */
    clr d0
    mov d0,(24,sp)          /* knot_idx = 0..318 */
    mov d0,(28,sp)          /* prev_Y = 0 */
    mov line_buf,a2         /* output knots: [Y_u8, cb_i8, cr_i8, 0] */

fs_knot_loop:
    mov (24,sp),d0
    /* Map knot_idx -> OM4H index k: 0->0, 1..63->257..319, 64..318->1..255 */
    cmp 0,d0
    beq fs_k_ready
    cmp 64,d0
    bcc 1f
    add 256,d0              /* 1..63 -> 257..319 */
    bra fs_k_ready
1:
    add -63,d0              /* 64..318 -> 1..255 */
fs_k_ready:
    add d0,d0               /* byte offset = 2*k */
    mov (4,sp),a0
    add d0,a0
    movhu (64,a0),d0        /* R (0..4095) */
    mov d0,(32,sp)
    movhu (704,a0),d1       /* G (0..4095) */
    mov d1,(36,sp)
    movhu (1344,a0),d2      /* B (0..4095) */
    mov d2,(40,sp)

    /* Y12 = (306*R + 601*G + 117*B + 512) >> 10 */
    mov 306,d3
    mul d3,d0
    mov 601,d3
    mul d3,d1
    add d1,d0
    mov 117,d3
    mul d3,d2
    add d2,d0
    add 512,d0
    lsr 10,d0
    mov d0,(44,sp)          /* Y12 */

    /* Cb8 = clamp(((B - Y12) * 2303 + 0x808000) >> 16, 0, 255) */
    mov (40,sp),d1
    sub d0,d1
    mov 2303,d2
    mul d2,d1
    add 0x808000,d1
    asr 16,d1
    mov clamp_zero,a1
    cmp -256,d1
    bge 1f
    mov -256,d1
1:
    cmp 511,d1
    ble 2f
    mov 511,d1
2:
    movbu (d1,a1),d1
    mov d1,(48,sp)          /* Cb8 */

    /* Cr8 = clamp(((R - Y12) * 2911 + 0x808000) >> 16, 0, 255) */
    mov (32,sp),d1
    sub d0,d1
    mov 2911,d2
    mul d2,d1
    add 0x808000,d1
    asr 16,d1
    cmp -256,d1
    bge 1f
    mov -256,d1
1:
    cmp 511,d1
    ble 2f
    mov 511,d1
2:
    movbu (d1,a1),d1
    mov d1,(52,sp)          /* Cr8 */

    /* Lookup cb_tab[Cb8] and cr_tab[Cr8] */
    mov (4,sp),a0
    add 18368,a0
    mov (48,sp),d0
    asl2 d0
    add d0,a0               /* a0 = &cb_tab[Cb8] */
    mov (4,sp),a1
    add 19392,a1
    mov (52,sp),d0
    asl2 d0
    add d0,a1               /* a1 = &cr_tab[Cr8] */

    /* Y_out = clamp((Y12 >> 4) + cb_tab.0 + cr_tab.0, prev_Y, 255) */
    mov (44,sp),d0
    lsr 4,d0
    movbu (0,a0),d1
    extb d1
    add d1,d0
    movbu (0,a1),d1
    extb d1
    add d1,d0
    mov (28,sp),d1          /* prev_Y */
    cmp d1,d0
    bge 1f
    mov d1,d0
1:
    cmp 255,d0
    ble 2f
    mov 255,d0
2:
    mov d0,(28,sp)
    movbu d0,(0,a2)

    /* cast_cb = clamp((Cb8 - 128) + cb_tab.1 + cr_tab.1, -24, 24) */
    mov (48,sp),d0
    add -128,d0
    movbu (1,a0),d1
    extb d1
    add d1,d0
    movbu (1,a1),d1
    extb d1
    add d1,d0
    cmp -24,d0
    bge 1f
    mov -24,d0
1:
    cmp 24,d0
    ble 2f
    mov 24,d0
2:
    movbu d0,(1,a2)

    /* cast_cr = clamp((Cr8 - 128) + cb_tab.2 + cr_tab.2, -24, 24) */
    mov (52,sp),d0
    add -128,d0
    movbu (2,a0),d1
    extb d1
    add d1,d0
    movbu (2,a1),d1
    extb d1
    add d1,d0
    cmp -24,d0
    bge 1f
    mov -24,d0
1:
    cmp 24,d0
    ble 2f
    mov 24,d0
2:
    movbu d0,(2,a2)

    inc4 a2
    mov (24,sp),d0
    inc d0
    mov d0,(24,sp)
    cmp 319,d0
    beq fs_interp_split
    jmp fs_knot_loop

    /* Linearly interpolate line_buf knots -> split_cb (+1808) & split_cr (+2064) with split_taper */
fs_interp_split:
    mov line_buf,a0         /* current knot j (0..318) */
    mov line_buf+318*4,a2   /* last knot */
    mov (8,sp),a3
    add 1808,a3             /* dst = split_cb[0]; split_cr[0] = (256,a3) */
    clr d2                  /* Y = 0..255 */
fs_sp_y:
    /* Advance a0 while a0 < a2 && knot[j+1].Y <= Y */
1:
    cmp a2,a0
    bcc 2f
    movbu (4,a0),d0
    cmp d2,d0
    bhi 2f
    inc4 a0
    bra 1b
2:
    /* Determine interpolation fraction between a0 and a0+4 */
    .macro fs_sp_ch col,dst_off
    movbu (\col,a0),d0
    extb d0                 /* v0 */
    cmp a2,a0
    bcc 8f                  /* at last knot -> use v0 */
    movbu (0,a0),d1         /* y0 */
    cmp d1,d2
    bls 8f                  /* Y <= y0 -> use v0 */
    movbu (4,a0),d3         /* y1 */
    sub d1,d3               /* dy = y1 - y0 */
    ble 8f
    movbu (4+\col,a0),d1    /* v1 */
    extb d1
    sub d0,d1               /* dv = v1 - v0 */
    movbu (0,a0),d0         /* y0 */
    mov d2,(32,sp)
    sub d0,d2               /* Y - y0 */
    mul d2,d1               /* dv * (Y - y0) */
    mov (32,sp),d2          /* restore Y */
    ext d1
    div d3,d1               /* (dv * (Y - y0)) / dy */
    movbu (\col,a0),d0
    extb d0
    add d1,d0
8:
    /* Taper near pure black and pure white: (v * split_taper[Y]) >> 7 */
    mov split_taper,a1
    movbu (d2,a1),d1
    mul d1,d0
    asr 7,d0
    movbu d0,(\dst_off,a3)
    .endm

    fs_sp_ch 1,0
    fs_sp_ch 2,256
    inc a3
    inc d2
    cmp 256,d2
    beq fs_finish
    jmp fs_sp_y

    /* ------------------------------------------------------------------------
       6. Request BODY's buffered path using a neutral Q10 map, write magic
       ------------------------------------------------------------------------ */
fs_finish:
    mov 0xaf1b463e,a0
    mov 64,d1
    mov 1024,d0
fs_neutral:
    movhu d0,(a0)
    add 2,a0
    add -1,d1
    bne fs_neutral
    movhu (0xaf1b4406),d0
    or 8,d0
    movhu d0,(0xaf1b4406)
    mov (8,sp),a3
    mov 0x354d4c46,d0
    mov d0,(a3)
    add 56,sp
    ret [d2,d3,a2,a3],20

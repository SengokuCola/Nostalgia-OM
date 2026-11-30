/* Pure-integer Baseline YCbCr 4:2:0 JPEG preview encoder for OM-3 in-camera DNG stitcher.
 *
 * Encodes a 752x576 (4-corner) or 752x272 (XPan) Baseline JPEG directly from the
 * L1-cached 6048xH uint16 RGGB Bayer canvas into the existing 144 KB strip buffer:
 *   [0 .. 143,359]      : JPEG bitstream (SOI .. EOI, typically ~40-70 KB)
 *   [143,360 .. 147,455]: 4 KB L1-cached scratch workspace (Y/Cb/Cr blocks, DCT tmp/out, state)
 */

.include "jpg-tables.inc"

.section .ext13,"ax"
.balign 4
.set S2_JPG_W,       752           /* 47 MCUs x 16 px (1/8 of 6048) */
.set S2_JPG_H4,      576           /* 36 MCUs x 16 px (1/8 of 4680) */
.set S2_JPG_HX,      272           /* 17 MCUs x 16 px (1/8 of 2224) */
.set S2_JPG_MCU_W,   47
.set S2_JPG_OX,      16            /* (6048 - 752*8) / 2 = 16 (even, preserves RGGB) */
.set S2_JPG_OY4,     36            /* (4680 - 576*8) / 2 = 36 (even, preserves RGGB) */
.set S2_JPG_OYX,     24            /* (2224 - 272*8) / 2 = 24 (even, preserves RGGB) */
.set S2_JPG_WS_OFF,  143360        /* 140 KB offset inside 144 KB strip buffer */
.set S2_JPG_LIM_OFF, 143000        /* hard output limit inside strip buffer */
/* Scratch workspace offsets from ws = out_buf + S2_JPG_WS_OFF */
.set WS_Y,           0             /* 16x16 s16 = 512 B (four 8x8 Y blocks: TL, TR, BL, BR @ +0,+128,+256,+384) */
.set WS_CB,          512           /* 8x8 s16 = 128 B */
.set WS_CR,          640           /* 8x8 s16 = 128 B */
.set WS_TMP,         768           /* 64 s32 = 256 B */
.set WS_OUT,         1024          /* 64 s32 = 256 B */
.set WS_ST,          1280          /* encoder state: +0 out_cur, +4 out_end, +8 bit_buf, +12 bit_cnt, +16..24 prev_dc, +28 canvas */

/* s2_jpg_encode (V18.2: Live WB + OM-3 sRGB Matrix + Embedded EXIF IFD1 160x128 Thumbnail!):
 *   a0 = canvas_base (cached uint16_t[6048*H])
 *   a1 = out_buf (cached 144 KB strip buffer)
 *   d0 = mode (1=XPan 752x272 + 160x64 thumb, 2=4-corner 752x576 + 160x128 thumb)
 * Returns d0 = JPEG byte length (0 on overflow).
 * Frame = 64 (locals 0..47, saved [d2,d3,a2,a3] at 48..63).
 * WS_ST layout: +0 out_cur, +4 out_end, +8 bit_buf, +12 bit_cnt, +16..24 prev_dc,
 *               +28 canvas, +32 rg (base 128), +36 bg (base 128), +40 step (36=thumb, 8=main). */
s2_jpg_encode:
 mov a0,(12,sp)                    /* canvas_base */
 mov a1,(16,sp)                    /* out_buf */
 mov d0,(20,sp)                    /* mode */
 /* Compute ws = out_buf + S2_JPG_WS_OFF */
 mov a1,a3
 add S2_JPG_WS_OFF,a3
 mov a3,(24,sp)                    /* ws */
 /* Initialize state at ws + WS_ST */
 mov a3,a2
 add WS_ST,a2
 mov a1,d1
 add S2_JPG_LIM_OFF,d1
 mov d1,(4,a2)                     /* out_end */
 mov a0,(28,a2)                    /* canvas_base */
 /* Load live camera WB (base-128 RG/BG), fallback OM-3 D65 [322, 172] */
 mov 322,d2
 mov 172,d3
 mov (s2_live_rg+0x40000000),d0
 mov (s2_live_bg+0x40000000),d1
 cmp 100,d0
 bcs 10f
 cmp 600,d0
 bcc 10f
 cmp 100,d1
 bcs 10f
 cmp 600,d1
 bcc 10f
 mov d0,d2
 mov d1,d3
10:
 mov d2,(32,a2)                    /* rg (base 128) */
 mov d3,(36,a2)                    /* bg (base 128) */
 /* 1. Copy EXIF header (SOI + APP1 + IFD0 + ExifIFD + IFD1) -> out_buf */
 mov (16,sp),a0
 mov s2_exif_hdr,a1
 mov S2_EXIF_HDR_LEN,d1
1:
 movbu (a1),d0
 movbu d0,(a0)
 inc a1
 inc a0
 add -1,d1
 bne 1b
 /* 2. Emit embedded IFD1 thumbnail JPEG at out_buf + S2_EXIF_HDR_LEN: SOI + s2_jpg_tbls */
 mov 0xff,d0
 movbu d0,(a0)
 mov 0xd8,d0
 movbu d0,(1,a0)
 add 2,a0
 mov a0,(44,sp)                    /* thumb_tbl_base */
 mov s2_jpg_tbls,a1
 mov S2_JPG_TBL_LEN,d1
11:
 movbu (a1),d0
 movbu d0,(a0)
 inc a1
 inc a0
 add -1,d1
 bne 11b
 mov a0,(a2)                       /* out_cur = after thumb SOS */
 /* Patch thumbnail SOF0: W=160, H=120 (or 64 for XPan), comp1 sampling = 0x21 (YUV 4:2:2, exact OM-3 stock!) */
 mov (44,sp),a0
 add S2_TBL_SOF_W_OFF,a0
 clr d0
 movbu d0,(a0)
 mov 160,d0
 movbu d0,(1,a0)
 mov 0x21,d0
 movbu d0,(4,a0)                   /* V18.4: comp1 = 0x21 (YUV 4:2:2, 16x8 MCU -> exact 160x120!) */
 mov (20,sp),d0
 mov 120,d1                        /* thumb H = 120 (15 MCUs x 8 px = 120 exact!) */
 mov 15,d2                         /* mcu_h = 15 */
 mov 180,d3                        /* oy = 180 (centers 120*36=4320 in 4680) */
 mov 36,a1                         /* step = 36 */
 cmp 1,d0
 bne 12f
 mov 64,d1                         /* XPan thumb H = 64 (8 MCUs x 8 px = 64) */
 mov 8,d2
 mov 88,d3                         /* oy = 88 (centers 64*32=2048 in 2224) */
 mov 32,a1                         /* step = 32 */
12:
 mov (44,sp),a0
 add S2_TBL_SOF_H_OFF,a0
 clr d0
 movbu d0,(a0)
 movbu d1,(1,a0)
 mov d2,(28,sp)                    /* mcu_h */
 mov d3,(32,sp)                    /* oy */
 mov a1,(40,a2)                    /* step (36 or 32) */
 mov 1,d0
 mov d0,(44,a2)                    /* is_422 = 1 (16x8 MCU: Y0, Y1, Cb, Cr) */
 clr d1
 mov d1,(8,a2); mov d1,(12,a2); mov d1,(16,a2); mov d1,(20,a2); mov d1,(24,a2)
 /* Encode 10 x mcu_h thumbnail MCUs (each 16x8 px in YUV 4:2:2) */
 clr d0
 mov d0,(36,sp)                    /* my */
.Ljt_my:
 mov (36,sp),d0
 mov (28,sp),d1
 cmp d1,d0
 bcc .Ljt_done
 clr d0
 mov d0,(40,sp)                    /* mx = 0..9 */
.Ljt_mx:
 mov (40,sp),d0
 cmp 10,d0
 bcc .Ljt_my_next
 mov (24,sp),a0                    /* ws */
 mov a0,a1
 add WS_ST,a1
 mov (40,a1),d2                    /* step (36 or 32) */
 mov d2,d1
 asl 4,d1                          /* x_mcu_stride = 16 * step */
 mov (40,sp),d0
 mulu d1,d0
 add 144,d0                        /* ox = 144 (even) */
 asl 3,d2                          /* y_mcu_stride = 8 * step (4:2:2 MCU height = 8!) */
 mov (36,sp),d1
 mulu d2,d1
 mov (32,sp),a1
 add a1,d1                         /* y0 */
 call s2_jpg_sample_mcu,[d2,d3,a2,a3],64
 mov (24,sp),a0; mov 0,d0;   mov 0,d1; call s2_jpg_enc_blk,[d2,d3,a2,a3],64
 mov (24,sp),a0; mov 128,d0; mov 0,d1; call s2_jpg_enc_blk,[d2,d3,a2,a3],64
 mov (24,sp),a0; mov WS_CB,d0; mov 1,d1; call s2_jpg_enc_blk,[d2,d3,a2,a3],64
 mov (24,sp),a0; mov WS_CR,d0; mov 2,d1; call s2_jpg_enc_blk,[d2,d3,a2,a3],64
 mov (40,sp),d0
 inc d0
 mov d0,(40,sp)
 bra .Ljt_mx
.Ljt_my_next:
 mov (36,sp),d0
 inc d0
 mov d0,(36,sp)
 bra .Ljt_my
.Ljt_done:
 /* Flush thumbnail bits + EOI (FF D9) */
 mov (24,sp),a2
 add WS_ST,a2
 mov (12,a2),d0
 cmp 0,d0
 beq 13f
 mov 8,d1
 sub d0,d1
 mov 0x7f,d0
 mov a2,a0
 call s2_jpg_putbits,[d2,a2],16
13:
 mov (a2),a0
 mov 0xff,d0; movbu d0,(a0)
 mov 0xd9,d0; movbu d0,(1,a0)
 add 2,a0
 mov a0,(a2)
 /* Compute thumb_len = out_cur - (out_buf + S2_EXIF_HDR_LEN) and patch APP1 + IFD1! */
 mov a0,d0
 mov (16,sp),d1
 add S2_EXIF_HDR_LEN,d1
 sub d1,d0                         /* d0 = thumb_len */
 mov (16,sp),a1
 add S2_IFD1_TLEN_OFF,a1
 movbu d0,(a1)
 mov d0,d1; lsr 8,d1; movbu d1,(1,a1)
 mov d0,d1; lsr 16,d1; movbu d1,(2,a1)
 mov d0,d1; lsr 24,d1; movbu d1,(3,a1)
 add S2_EXIF_BODY_BASE,d0          /* APP1 length = 372 + thumb_len (big-endian at out_buf+4) */
 mov (16,sp),a1
 mov d0,d1; lsr 8,d1; movbu d1,(4,a1)
 movbu d0,(5,a1)
 /* 3. Copy main JPEG tables (DQT + SOF0 + DHT + SOS) at out_cur */
 mov a0,(44,sp)                    /* main_tbl_base */
 mov s2_jpg_tbls,a1
 mov S2_JPG_TBL_LEN,d1
14:
 movbu (a1),d0
 movbu d0,(a0)
 inc a1
 inc a0
 add -1,d1
 bne 14b
 mov a0,(a2)                       /* out_cur = after main SOS */
 /* Set H in main SOF0 header and mcu_h / oy, step = 8 */
 mov (20,sp),d0
 mov S2_JPG_H4,d1
 mov 36,d2                         /* mcu_h = 36 */
 mov S2_JPG_OY4,d3
 cmp 1,d0
 bne 2f
 mov S2_JPG_HX,d1
 mov 17,d2                         /* mcu_h = 17 */
 mov S2_JPG_OYX,d3
2:
 mov d2,(28,sp)                    /* mcu_h */
 mov d3,(32,sp)                    /* oy */
 mov (44,sp),a0
 add S2_TBL_SOF_H_OFF,a0
 mov d1,d0
 lsr 8,d0
 movbu d0,(a0)                     /* H high byte (big-endian) */
 movbu d1,(1,a0)                   /* H low byte */
 mov 8,d0
 mov d0,(40,a2)                    /* step = 8 for 752x576 main preview */
 clr d0
 mov d0,(44,a2)                    /* is_422 = 0 (YUV 4:2:0, 16x16 MCU) */
 clr d1
 mov d1,(8,a2); mov d1,(12,a2); mov d1,(16,a2); mov d1,(20,a2); mov d1,(24,a2)
 /* Loop over MCUs: my = 0..mcu_h-1, mx = 0..46 */
 clr d0
 mov d0,(36,sp)                    /* my */
.Lj_my_loop:
 mov (36,sp),d0
 mov (28,sp),d1
 cmp d1,d0
 bcc .Lj_finish
 clr d0
 mov d0,(40,sp)                    /* mx */
.Lj_mx_loop:
 mov (40,sp),d0
 cmp S2_JPG_MCU_W,d0
 bcc .Lj_my_next
 /* Sample 16x16 MCU from Bayer canvas into ws+WS_Y (4 blocks), WS_CB, WS_CR */
 mov (24,sp),a0                    /* ws */
 mov (40,sp),d0                    /* mx */
 asl 7,d0                          /* mx * 16 * 8 = mx * 128 canvas px */
 add S2_JPG_OX,d0                  /* x0 */
 mov (36,sp),d1                    /* my */
 asl 7,d1                          /* my * 128 canvas px */
 mov (32,sp),a1
 add a1,d1                         /* y0 */
 call s2_jpg_sample_mcu,[d2,d3,a2,a3],64
 /* Encode 4 Y blocks (TL, TR, BL, BR), then Cb, then Cr */
 mov (24,sp),a0
 mov 0,d0                          /* block offset = 0 (Y0) */
 mov 0,d1                          /* comp = 0 (Y) */
 call s2_jpg_enc_blk,[d2,d3,a2,a3],64
 mov (24,sp),a0
 mov 128,d0                        /* Y1 */
 mov 0,d1
 call s2_jpg_enc_blk,[d2,d3,a2,a3],64
 mov (24,sp),a0
 mov 256,d0                        /* Y2 */
 mov 0,d1
 call s2_jpg_enc_blk,[d2,d3,a2,a3],64
 mov (24,sp),a0
 mov 384,d0                        /* Y3 */
 mov 0,d1
 call s2_jpg_enc_blk,[d2,d3,a2,a3],64
 mov (24,sp),a0
 mov WS_CB,d0                      /* Cb */
 mov 1,d1
 call s2_jpg_enc_blk,[d2,d3,a2,a3],64
 mov (24,sp),a0
 mov WS_CR,d0                      /* Cr */
 mov 2,d1
 call s2_jpg_enc_blk,[d2,d3,a2,a3],64
 /* Check overflow */
 mov (24,sp),a2
 add WS_ST,a2
 mov (a2),d0
 mov (4,a2),d1
 cmp d1,d0
 bcc .Lj_ovf
 mov (40,sp),d0
 inc d0
 mov d0,(40,sp)
 bra .Lj_mx_loop
.Lj_my_next:
 mov (36,sp),d0
 inc d0
 mov d0,(36,sp)
 bra .Lj_my_loop
.Lj_finish:
 /* Flush remaining bits (pad with 1-bits to byte boundary) + emit EOI (0xFF 0xD9) */
 mov (24,sp),a2
 add WS_ST,a2
 mov (12,a2),d0                    /* bit_cnt */
 cmp 0,d0
 beq 3f
 mov 8,d1
 sub d0,d1                         /* pad = 8 - bit_cnt */
 mov 0x7f,d0
 mov a2,a0
 call s2_jpg_putbits,[d2,a2],16
3:
 mov (a2),a0
 mov 0xff,d0
 movbu d0,(a0)
 mov 0xd9,d0
 movbu d0,(1,a0)
 add 2,a0
 mov a0,(a2)
 /* Return total length = out_cur - out_buf */
 mov a0,d0
 mov (16,sp),d1
 sub d1,d0
 ret [d2,d3,a2,a3],64
.Lj_ovf:
 clr d0
 ret [d2,d3,a2,a3],64

/* s2_jpg_sample_mcu: a0 = ws, d0 = x0 (even), d1 = y0 (even).
 * Fills 4 Y 8x8 blocks (ws+0, +128, +256, +384) and Cb (ws+512), Cr (ws+640).
 * Frame = 64 (locals 0..47, saved regs 48..63). */
s2_jpg_sample_mcu:
 mov a0,(12,sp)                    /* ws */
 mov d0,(16,sp)                    /* x0 */
 mov d1,(20,sp)                    /* y0 */
 mov a0,a2
 add WS_ST,a2
 mov (28,a2),a2                    /* canvas_base */
 mov a2,(24,sp)
 clr d2                            /* py = 0..15 (4:2:0) or 0..7 (4:2:2) */
.Lsm_y:
 mov (12,sp),a0
 add WS_ST,a0
 mov (44,a0),d0                    /* is_422 */
 cmp 0,d0
 beq 101f
 cmp 8,d2
 bcc .Lsm_done
 bra 102f
101:
 cmp 16,d2
 bcc .Lsm_done
102:
 /* row_y = y0 + py * step; row_ptr0 = canvas + row_y * 6048 * 2 */
 mov (12,sp),a0
 add WS_ST,a0
 mov (40,a0),d1                    /* step (8 or 36) */
 mov d2,d0
 mulu d1,d0
 mov (20,sp),d1
 add d1,d0
 mov S2_CANVAS_W * 2,d1
 mulu d1,d0
 mov (24,sp),a2
 add d0,a2                         /* a2 = row_ptr0 */
 mov (16,sp),d0
 add d0,d0                         /* x0 * 2 */
 add d0,a2                         /* a2 = &canvas[row_y][x0] */
 clr d3                            /* px = 0..15 */
.Lsm_x:
 cmp 16,d3
 bcc .Lsm_ynext
 /* V18.2: Read 2x2 RGGB quad, apply live WB (base 128) + OM-3 Q8 sRGB matrix + gamma! */
 mov (12,sp),a0
 add WS_ST,a0
 movhu (a2),d0                     /* R */
 add -254,d0
 cmp 0,d0
 bge 1f
 clr d0
1:
 mov (32,a0),d1                    /* rg (base 128) */
 mulu d1,d0
 lsr 7,d0
 cmp 4095,d0
 bls 2f
 mov 4095,d0
2:
 mov d0,(28,sp)                    /* R_lin (0..4095) */
 /* G_lin = ((Gr + Gb) >> 1) - 254 */
 movhu (2,a2),d0                   /* Gr */
 mov a2,a1
 add S2_CANVAS_W * 2,a1
 movhu (a1),d1                     /* Gb */
 add d1,d0
 lsr 1,d0
 add -254,d0
 cmp 0,d0
 bge 3f
 clr d0
3:
 cmp 4095,d0
 bls 4f
 mov 4095,d0
4:
 mov d0,(32,sp)                    /* G_lin (0..4095) */
 /* B_lin = (B - 254) * bg >> 7 */
 movhu (2,a1),d0                   /* B */
 add -254,d0
 cmp 0,d0
 bge 5f
 clr d0
5:
 mov (36,a0),d1                    /* bg (base 128) */
 mulu d1,d0
 lsr 7,d0
 cmp 4095,d0
 bls 6f
 mov 4095,d0
6:
 mov d0,(36,sp)                    /* B_lin (0..4095) */
 /* OM-3 Q8 CamRGB -> sRGB matrix:
  *   Rs = ( 377*R -  77*G -  44*B) >> 8
  *   Gs = ( -46*R + 407*G - 105*B) >> 8
  *   Bs = (   3*R - 116*G + 369*B) >> 8 */
 mov s2_jpg_gamma,a0
 mov (28,sp),d0; mov 377,d1; mul d1,d0; mov d0,a1
 mov (32,sp),d0; mov -77,d1; mul d1,d0; add d0,a1
 mov (36,sp),d0; mov -44,d1; mul d1,d0; add a1,d0
 asr 8,d0
 cmp 0,d0; bge 61f; clr d0
61: cmp 4095,d0; bls 62f; mov 4095,d0
62: lsr 4,d0; movbu (d0,a0),d0; mov d0,(44,sp)   /* sR temp in (44,sp) */
 mov (28,sp),d0; mov -46,d1; mul d1,d0; mov d0,a1
 mov (32,sp),d0; mov 407,d1; mul d1,d0; add d0,a1
 mov (36,sp),d0; mov -105,d1; mul d1,d0; add a1,d0
 asr 8,d0
 cmp 0,d0; bge 63f; clr d0
63: cmp 4095,d0; bls 64f; mov 4095,d0
64: lsr 4,d0; movbu (d0,a0),d0; mov d0,(40,sp)   /* sG temp in (40,sp) */
 mov (28,sp),d0; mov 3,d1;   mul d1,d0; mov d0,a1
 mov (32,sp),d0; mov -116,d1; mul d1,d0; add d0,a1
 mov (36,sp),d0; mov 369,d1; mul d1,d0; add a1,d0
 asr 8,d0
 cmp 0,d0; bge 65f; clr d0
65: cmp 4095,d0; bls 66f; mov 4095,d0
66: lsr 4,d0; movbu (d0,a0),d0
 mov d0,(36,sp)                    /* sB (0..255) */
 mov (44,sp),d0; mov d0,(28,sp)    /* sR (0..255) */
 mov (40,sp),d0; mov d0,(32,sp)    /* sG (0..255) */
 /* Y = ((77*R + 150*G + 29*B) >> 8) - 128 */
 mov (28,sp),d0
 mov 77,d1
 mulu d1,d0
 mov d0,(40,sp)
 mov (32,sp),d0
 mov 150,d1
 mulu d1,d0
 mov (40,sp),d1
 add d0,d1
 mov d1,(40,sp)
 mov (36,sp),d0
 mov 29,d1
 mulu d1,d0
 mov (40,sp),d1
 add d1,d0
 lsr 8,d0
 add -128,d0
 mov d0,(40,sp)                    /* save Y */
 /* Store Y into appropriate 8x8 block: blk = ((py>>3)*2 + (px>>3))*128 + ((py&7)*8 + (px&7))*2 */
 mov d2,d1
 and 8,d1
 asl 5,d1                          /* (py>=8) ? 256 : 0 */
 mov d3,d0
 and 8,d0
 asl 4,d0                          /* (px>=8) ? 128 : 0 */
 add d0,d1
 mov d2,d0
 and 7,d0
 asl 4,d0                          /* (py&7)*16 */
 add d0,d1
 mov d3,d0
 and 7,d0
 add d0,d0                         /* (px&7)*2 */
 add d0,d1
 mov (12,sp),a0
 add d1,a0
 mov (40,sp),d0
 movhu d0,(a0)
 /* Subsample Cb/Cr: on even (px, py) for 4:2:0, or on even px for EVERY py=0..7 for 4:2:2! */
 mov (12,sp),a0
 add WS_ST,a0
 mov (44,a0),d1                    /* is_422 */
 cmp 0,d1
 bne 71f
 mov d2,d0
 or d3,d0
 btst 1,d0
 bne .Lsm_xnext
 bra 72f
71:
 btst 1,d3
 bne .Lsm_xnext
72:
 /* Cb = ((-43*R - 85*G + 128*B) >> 8) */
 mov (36,sp),d0
 asl 7,d0                          /* 128*B */
 mov d0,(40,sp)
 mov (28,sp),d0
 mov 43,d1
 mulu d1,d0
 mov (40,sp),d1
 sub d0,d1
 mov d1,(40,sp)
 mov (32,sp),d0
 mov 85,d1
 mulu d1,d0
 mov (40,sp),d1
 sub d0,d1
 asr 8,d1
 mov d1,(40,sp)                    /* save Cb */
 /* dst_c offset: py*8 + px (4:2:0, py even) OR py*16 + px (4:2:2, py=0..7) */
 mov (12,sp),a0
 add WS_ST,a0
 mov (44,a0),d0                    /* is_422 */
 mov d2,d1
 asl 3,d1
 cmp 0,d0
 beq 73f
 add d1,d1                         /* py * 16 for 4:2:2 */
73:
 add d3,d1
 mov (12,sp),a0
 add WS_CB,a0
 add d1,a0
 mov (40,sp),d0
 movhu d0,(a0)
 /* Cr = ((128*R - 107*G - 21*B) >> 8) */
 mov (28,sp),d0
 asl 7,d0                          /* 128*R */
 mov d0,(40,sp)
 mov (32,sp),d0
 mov 107,d1
 mulu d1,d0
 mov (40,sp),d1
 sub d0,d1
 mov d1,(40,sp)
 mov (36,sp),d0
 mov 21,d1
 mulu d1,d0
 mov (40,sp),d1
 sub d0,d1
 asr 8,d1
 mov d1,(40,sp)                    /* save Cr */
 mov (12,sp),a0
 add WS_ST,a0
 mov (44,a0),d0                    /* is_422 */
 mov d2,d1
 asl 3,d1
 cmp 0,d0
 beq 74f
 add d1,d1                         /* py * 16 for 4:2:2 */
74:
 add d3,d1
 mov (12,sp),a0
 add WS_CR,a0
 add d1,a0
 mov (40,sp),d0
 movhu d0,(a0)
.Lsm_xnext:
 mov (12,sp),a0
 add WS_ST,a0
 mov (40,a0),d0                    /* step (8 or 36) */
 add d0,d0                         /* step * 2 bytes */
 add d0,a2
 inc d3
 bra .Lsm_x
.Lsm_ynext:
 inc d2
 bra .Lsm_y
.Lsm_done:
 ret [d2,d3,a2,a3],64

/* s2_jpg_enc_blk: 2D separable 8x8 DCT + quantize + zig-zag + Huffman encode.
 * Inputs: a0 = ws, d0 = blk_offset (0/128/256/384/512/640), d1 = comp (0=Y, 1=Cb, 2=Cr).
 * Frame = 64 (locals 0..47, saved regs 48..63). */
s2_jpg_enc_blk:
 mov a0,(12,sp)                    /* ws */
 mov d0,(16,sp)                    /* blk_off */
 mov d1,(20,sp)                    /* comp */
 /* Pass 1 (rows): tmp[y*8 + u] = (sum_{x=0..7} in[y*8+x] * cos[u*8+x]) >> 8 */
 add d0,a0                         /* a0 = in_blk (64 s16) */
 mov a0,(24,sp)
 mov (12,sp),a3
 add WS_TMP,a3                     /* a3 = tmp[0] (64 s32) */
 clr d2                            /* y = 0..7 */
.Ldct1_y:
 cmp 8,d2
 bcc .Ldct2
 clr d3                            /* u = 0..7 */
.Ldct1_u:
 cmp 8,d3
 bcc .Ldct1_ynext
 /* a0 = &in[y*8], a1 = &cos[u*8] */
 mov d2,d0
 asl 4,d0                          /* y * 16 B */
 mov (24,sp),a0
 add d0,a0
 mov d3,d0
 asl 4,d0                          /* u * 16 B */
 mov s2_jpg_cos,a1
 add d0,a1
 clr d0                            /* sum = 0 */
 mov 8,a2                          /* x = 8..1 */
1:
 movhu (a0),d1
 exth d1
 mov d0,(28,sp)
 movhu (a1),d0
 exth d0
 mul d1,d0
 mov (28,sp),d1
 add d1,d0
 add 2,a0
 add 2,a1
 add -1,a2
 bne 1b
 asr 8,d0
 mov d0,(a3)
 inc4 a3
 inc d3
 bra .Ldct1_u
.Ldct1_ynext:
 inc d2
 bra .Ldct1_y

.Ldct2:
 /* Pass 2 (cols): out[v*8 + u] = (sum_{y=0..7} tmp[y*8+u] * cos[v*8+y]) >> 12 */
 mov (12,sp),a3
 add WS_OUT,a3
 clr d2                            /* v = 0..7 */
.Ldct2_v:
 cmp 8,d2
 bcc .Lquant
 clr d3                            /* u = 0..7 */
.Ldct2_u:
 cmp 8,d3
 bcc .Ldct2_vnext
 mov d3,d0
 asl 2,d0                          /* u * 4 B */
 mov (12,sp),a0
 add WS_TMP,a0
 add d0,a0                         /* &tmp[0*8 + u] */
 mov d2,d0
 asl 4,d0                          /* v * 16 B */
 mov s2_jpg_cos,a1
 add d0,a1                         /* &cos[v*8 + 0] */
 clr d0
 mov 8,a2
2:
 mov (a0),d1
 mov d0,(28,sp)
 movhu (a1),d0
 exth d0
 mul d1,d0
 mov (28,sp),d1
 add d1,d0
 add 32,a0                         /* next row (+8 s32 = +32 B) */
 add 2,a1
 add -1,a2
 bne 2b
 asr 12,d0
 mov d0,(a3)
 inc4 a3
 inc d3
 bra .Ldct2_u
.Ldct2_vnext:
 inc d2
 bra .Ldct2_v

.Lquant:
 /* Quantize & Huffman-encode DC + 63 AC coefficients in zig-zag order! */
 mov (20,sp),d0
 mov s2_jpg_qy,a0
 mov s2_jpg_dcy_c,a1
 mov s2_jpg_dcy_l,a2
 cmp 0,d0
 beq 3f
 mov s2_jpg_qc,a0
 mov s2_jpg_dcc_c,a1
 mov s2_jpg_dcc_l,a2
3:
 mov a0,(28,sp)                    /* q_tab (64 u8 in zig-zag order) */
 mov a1,(32,sp)                    /* dc_c */
 mov a2,(36,sp)                    /* dc_l */
 /* DC coeff = round(out[0] / q[0]) */
 mov (12,sp),a3
 add WS_OUT,a3
 mov (a3),d0                       /* out[0] */
 movbu (a0),d1                     /* q[0] */
 call s2_jpg_div_round,[],0        /* d0 = quantized DC */
 /* diff = DC - prev_dc[comp]; prev_dc[comp] = DC */
 mov (12,sp),a2
 add WS_ST + 16,a2
 mov (20,sp),d1
 asl 2,d1
 add d1,a2
 mov (a2),d1
 mov d0,(a2)
 sub d1,d0                         /* d0 = dc_diff */
 /* Emit DC Huffman symbol + magnitude bits */
 mov d0,(40,sp)                    /* save diff */
 call s2_jpg_cat,[],0              /* d0 = cat (0..11) */
 mov d0,d2                         /* save cat */
 mov (32,sp),a1
 add d0,d0
 movhu (d0,a1),d0                  /* huff_code */
 mov (36,sp),a1
 movbu (d2,a1),d1                  /* huff_len */
 mov (12,sp),a0
 add WS_ST,a0
 call s2_jpg_putbits,[d2,a2],16
 cmp 0,d2
 beq .Lac_start
 mov (40,sp),d0                    /* diff */
 cmp 0,d0
 bge 4f
 add -1,d0                         /* negative: diff - 1 (ones' complement) */
4:
 mov d2,d1                         /* bit len = cat */
 mov (12,sp),a0
 add WS_ST,a0
 call s2_jpg_putbits,[d2,a2],16

.Lac_start:
 mov (20,sp),d0
 mov s2_jpg_acy_c,a1
 mov s2_jpg_acy_l,a2
 cmp 0,d0
 beq 5f
 mov s2_jpg_acc_c,a1
 mov s2_jpg_acc_l,a2
5:
 mov a1,(32,sp)                    /* ac_c */
 mov a2,(36,sp)                    /* ac_l */
 mov 1,d2                          /* k = 1..63 (zig-zag index) */
 clr d3                            /* zero_run = 0 */
.Lac_loop:
 cmp 64,d2
 bcc .Lac_eob
 /* val = round(out[zz[k]] / q[k]) */
 mov s2_jpg_zz,a0
 movbu (d2,a0),d0
 asl 2,d0
 mov (12,sp),a1
 add WS_OUT,a1
 mov (d0,a1),d0                    /* out[zz[k]] */
 mov (28,sp),a0
 movbu (d2,a0),d1                  /* q[k] */
 call s2_jpg_div_round,[],0
 cmp 0,d0
 bne .Lac_nz
 inc d3                            /* zero_run++ */
 inc d2
 bra .Lac_loop
.Lac_nz:
 mov d0,(40,sp)                    /* save coeff */
 /* Emit ZRL (0xF0) while zero_run >= 16 */
6:
 cmp 16,d3
 bcs 7f
 add -16,d3
 mov (32,sp),a1
 mov 0xf0 * 2,d0
 movhu (d0,a1),d0
 mov (36,sp),a1
 mov 0xf0,d1
 movbu (d1,a1),d1
 mov (12,sp),a0
 add WS_ST,a0
 call s2_jpg_putbits,[d2,a2],16
 bra 6b
7:
 mov (40,sp),d0
 call s2_jpg_cat,[],0              /* d0 = cat (1..10) */
 mov d0,(44,sp)                    /* save cat */
 mov d3,d1
 asl 4,d1
 or d0,d1                          /* sym = (zero_run << 4) | cat */
 mov d1,d0
 add d0,d0
 mov (32,sp),a1
 movhu (d0,a1),d0                  /* code */
 mov (36,sp),a1
 movbu (d1,a1),d1                  /* len */
 mov (12,sp),a0
 add WS_ST,a0
 call s2_jpg_putbits,[d2,a2],16
 mov (40,sp),d0
 cmp 0,d0
 bge 8f
 add -1,d0
8:
 mov (44,sp),d1
 mov (12,sp),a0
 add WS_ST,a0
 call s2_jpg_putbits,[d2,a2],16
 clr d3
 inc d2
 bra .Lac_loop

.Lac_eob:
 cmp 0,d3
 beq 9f
 /* Emit EOB (sym = 0x00) */
 mov (32,sp),a1
 movhu (a1),d0
 mov (36,sp),a1
 movbu (a1),d1
 mov (12,sp),a0
 add WS_ST,a0
 call s2_jpg_putbits,[d2,a2],16
9:
 ret [d2,d3,a2,a3],64

/* s2_jpg_div_round: signed d0 / unsigned d1 (rounded to nearest). Uses d0, d1, a0, a1. */
s2_jpg_div_round:
 mov d0,a0                         /* save numerator */
 mov d1,d0
 lsr 1,d0                          /* half = d1 >> 1 */
 mov a0,a1
 cmp 0,a1
 blt 1f
 add a0,d0                         /* num + half */
 ext d0
 div d1,d0
 ret [],0
1:
 mov d0,a1                         /* half */
 mov a0,d0                         /* num */
 sub a1,d0                         /* num - half */
 ext d0
 div d1,d0
 ret [],0

/* s2_jpg_cat: magnitude bit-length of signed d0 (0..11). Uses d0, d1. */
s2_jpg_cat:
 cmp 0,d0
 bge 1f
 clr d1
 sub d0,d1
 mov d1,d0
1:
 clr d1
2:
 cmp 0,d0
 beq 3f
 lsr 1,d0
 inc d1
 bra 2b
3:
 mov d1,d0
 ret [],0

/* s2_jpg_putbits: a0 = state ptr (WS_ST), d0 = bits (low d1 bits), d1 = nbits (1..16).
 * Writes big-endian bytes with 0xFF -> 0xFF 0x00 stuffing. Frame = [d2,a2],16. */
s2_jpg_putbits:
 cmp 0,d1
 beq 9f
 mov a0,a2                         /* state ptr */
 mov d1,d2                         /* nbits */
 /* Mask d0 to low d2 bits: d0 = (d0 << (32-d2)) >> (32-d2) */
 mov 32,d1
 sub d2,d1
 asl d1,d0
 lsr d1,d0
 /* bit_buf = (bit_buf << nbits) | bits */
 mov (8,a2),d1
 asl d2,d1
 or d1,d0                          /* d0 = bit_buf */
 /* bit_cnt += nbits */
 mov (12,a2),d1
 add d2,d1
 mov d1,d2                         /* d2 = bit_cnt */
1:
 cmp 8,d2
 bcs 3f
 add -8,d2
 mov d0,d1
 lsr d2,d1
 and 0xff,d1                       /* byte to emit */
 mov (a2),a0                       /* out_cur */
 mov (4,a2),a1                     /* out_end */
 cmp a1,a0
 bcc 2f
 movbu d1,(a0)
 inc a0
 cmp 0xff,d1
 bne 2f
 clr d1
 movbu d1,(a0)                     /* JPEG 0xFF -> 0xFF 0x00 byte stuffing! */
 inc a0
2:
 mov a0,(a2)
 bra 1b
3:
 mov d0,(8,a2)
 mov d2,(12,a2)
9:
 ret [d2,a2],16

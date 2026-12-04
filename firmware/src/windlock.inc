/* ------------------------------------------------------------------ Manual Film Wind Lock ("请过片")
 * After a still capture completes (sb_record_done -> wl_on_shot):
 *   - Sets WL_NEED = 1, WL_TICKS = 0 (uncached alias +0x40000000 for cross-core visibility).
 *   - Blocks next shot (in both HLS lg_pr S1 press and GUI 0x0801 fb_event).
 *   - Displays pitch-black full-screen IMG2 overlay with "请过片", "搓动后拨轮 →", and a 6-bar progress meter.
 *   - Spinning the rear dial (0x1010003) 6 detents advances the film, clears WL_NEED = 0, and restores live view!
 */
.section .ext13,"ax"

 .set WL_GOAL,      6
 .set WL_BLACK,     0x80008000      /* Y0=0,   Cb=128, Y1=0,   Cr=128 */
 .set WL_WHITE,     0x80f580f5      /* Leica: crisp neutral white (#F5F5F5) */
 .set WL_WHITE_FL,  0x8be974e9      /* Film:  warm 2700K incandescent ivory (#FFEED0) */
 .set WL_AMBER,     0x7f9b829b      /* Leica: cool silver-grey subtitle (#9A9AA0) */
 .set WL_AMBER_FL,  0x97ba63ba      /* Film:  seasoned brass amber subtitle (#E5B25C) */
 .set WL_AMBER_ST,  0x8ec46cc4      /* Stock: warm amber subtitle */
 .set WL_GOLD,      0xef476747      /* Leica: iconic Leica Red (#E2001A) progress bar */
 .set WL_GOLD_FL,   0x9cc059c0      /* Film:  glowing tungsten brass (#F0B849) progress bar */
 .set WL_GOLD_ST,   0x94d860d8      /* Stock: warm gold progress bar */
 .set WL_DIM,       0x802a802a      /* Dark graphite empty segment */
 .set WL_DIM_FL,    0x84287a28      /* Warm bronze empty sprocket recess */

 .balign 4
wl_need:  .long 0
wl_ticks: .long 0
 .set WL_NEED,  wl_need + 0x40000000
 .set WL_TICKS, wl_ticks + 0x40000000

/* wl_on_shot: called from sb_record_done when a real still JPEG finishes saving. Preserves all regs except d0.
 * Only arms when Cam2 -> Computational Modes -> 手动过片 (MF_CFG_WIND) == 1; when OFF, clears any residue. */
wl_on_shot:
 .ifdef OM3_IS_TRAVEL_STAGED
 ret [],0
 .endif
 mov (MF_CFG_WIND),d0
 cmp 0,d0
 beq 1f
 mov 1,d0
 mov d0,(WL_NEED)
 clr d0
 mov d0,(WL_TICKS)
 ret [],0
1:
 clr d0
 mov d0,(WL_NEED)
 mov d0,(WL_TICKS)
 ret [],0

/* wl_event: `call wl_event,[d2,d3,a2,a3],24`, a0 = event struct, d0 = event code
 * Called from fb_event when LG_GUI == 0x0801, UI_PSW == 2, and WL_NEED != 0.
 * Returns d0 = 1 (consumed) or 0 (pass through, e.g. MENU / PLAY). */
wl_event:
 mov d0,d2                          /* event code */
 mov a0,a2                          /* event struct */
 /* Let MENU (0x100001e..1f) and PLAY (0x1000020..21) pass so user is never trapped */
 cmp 0x100001e,d2
 bcs 1f
 cmp 0x1000021,d2
 bls wl_pass
1:
 /* Check Rear Dial (0x1010002 on OM-3, or grouped 0x1010005/0x1010003 carrying 0x1010002 at (4,a2)) */
 cmp 0x1010002,d2
 beq wl_rear_dial
 cmp 0x1010005,d2
 beq 2f
 cmp 0x1010003,d2
 bne wl_block
2:
 mov (4,a2),d0
 cmp 0x1010002,d0
 bne wl_block

wl_rear_dial:
 mov 0x1010002,d0
 call fb_dial_delta,[d2,a2],16
 cmp 0,d0
 beq wl_block
 cmp 0,d0
 bgt 3f
 /* Accept either direction of rear dial spin: d0 = -d0 */
 mov d0,d1
 clr d0
 sub d1,d0
3:
 cmp WL_GOAL,d0
 bls 4f
 mov WL_GOAL,d0
4:
 mov (WL_TICKS),d1
 add d0,d1
 cmp WL_GOAL,d1
 bcs 5f
 /* Film wound! Unlock next shot and clear black overlay */
 clr d0
 mov d0,(WL_TICKS)
 mov d0,(WL_NEED)
 bra wl_block
5:
 mov d1,(WL_TICKS)
wl_block:
 mov 1,d0
 ret [d2,d3,a2,a3],24
wl_pass:
 clr d0
 ret [d2,d3,a2,a3],24

/* wl_blit_1bit: `call wl_blit_1bit,[d2,d3,a2,a3],36`
 *   a0 = 1-bit MSB-first bitmap (240 px wide = 30 bytes/row)
 *   a1 = dst page_buf + y0 * FB_PITCH + x0 * 2 (x0 even!)
 *   d0 = height in rows
 *   d1 = 32-bit YC422 ink word (used for pairs where either pixel is set; per-pixel Y applied)
 * Locals: (4) ink_y, (8) ink_cb, (12) ink_cr, (16) row_ptr */
wl_blit_1bit:
 mov d1,d2
 and 0xff,d2
 mov d2,(4,sp)                      /* ink_y */
 mov d1,d2
 lsr 8,d2
 and 0xff,d2
 mov d2,(8,sp)                      /* ink_cb */
 mov d1,d2
 lsr 24,d2
 and 0xff,d2
 mov d2,(12,sp)                     /* ink_cr */
 mov a0,a2                          /* src bmp */
 mov d0,d3                          /* rows remaining */
1:
 mov a1,(16,sp)                     /* row start */
 mov a1,a3
 mov 30,d2                          /* 30 bytes = 240 pixels = 120 YC422 pairs */
2:
 movbu (a2),d0
 inc a2
 cmp 0,d0
 beq 5f                             /* fast skip empty 8-pixel byte */
 /* Loop 4 pixel pairs (MSB to LSB): bits 7&6, then asl 2 */
 mov 4,a0                           /* pair count in this byte */
3:
 btst 0xc0,d0
 beq 4f
 mov (8,sp),d1
 movbu d1,(1,a3)
 mov (12,sp),d1
 movbu d1,(3,a3)
 btst 0x80,d0
 beq 31f
 mov (4,sp),d1
 movbu d1,(0,a3)
31:
 btst 0x40,d0
 beq 4f
 mov (4,sp),d1
 movbu d1,(2,a3)
4:
 asl 2,d0
 inc4 a3
 add -1,a0
 cmp 0,a0
 bne 3b
 bra 6f
5:
 add 16,a3                          /* fast skip 8 empty pixels = 16 bytes in YC422 */
6:
 add -1,d2
 bne 2b
 mov (16,sp),a1
 add FB_PITCH,a1
 add -1,d3
 bne 1b
 ret [d2,d3,a2,a3],36

/* wl_fill_rect: `call wl_fill_rect,[d2,d3,a2,a3],24`
 *   a1 = top-left aligned pointer in YC422 page, d0 = width in pairs (32-bit words), d1 = height, a0 = YC422 word */
wl_fill_rect:
 mov d0,d3                          /* pairs/row */
 mov d1,d2                          /* rows */
 mov a0,d0                          /* color word */
1:
 mov a1,a2
 mov d3,d1
2:
 mov d0,(a2)
 inc4 a2
 add -1,d1
 bne 2b
 add FB_PITCH,a1
 add -1,d2
 bne 1b
 ret [d2,d3,a2,a3],24

/* wl_draw: `call wl_draw,[d2,d3,a2,a3],32`, a1 = YC422 page buffer (640*600 B), d0 = WL_TICKS (0..6) */
wl_draw:
 mov a1,(4,sp)                      /* page base */
 mov d0,(8,sp)                      /* ticks */

 /* 1. Fill entire page (640 * 600 = 96,000 words) with pure black 0x80008000 */
 mov WL_BLACK,d0
 mov 96000,d1
 mov a1,a2
1:
 mov d0,(0,a2)
 mov d0,(4,a2)
 mov d0,(8,a2)
 mov d0,(12,a2)
 add 16,a2
 add -4,d1
 bne 1b

 /* 2. Blit "请过片" (240x64) at x=16, y=210 */
 mov (4,sp),a1
 mov 210 * FB_PITCH + 16 * 2,d0
 add d0,a1
 mov wl_title_bmp,a0
 mov WL_WHITE,d1
 mov (MF_CFG_THEME),d0
 cmp 2,d0
 bne 14f
 mov WL_WHITE_FL,d1
14:
 mov 64,d0
 call wl_blit_1bit,[d2,d3,a2,a3],36

 /* 3. Blit "搓动后拨轮 →" (240x32) at x=16, y=296 */
 mov (4,sp),a1
 mov 296 * FB_PITCH + 16 * 2,d0
 add d0,a1
 mov wl_sub_bmp,a0
 mov WL_AMBER,d1
 mov (MF_CFG_THEME),d0
 cmp 0,d0
 bne 16f
 mov WL_AMBER_ST,d1
 bra 15f
16:
 cmp 2,d0
 bne 15f
 mov WL_AMBER_FL,d1
15:
 mov 32,d0
 call wl_blit_1bit,[d2,d3,a2,a3],36

 /* 4. Draw 6 mechanical film-sprocket progress bars at y=354, x = 24 + i*38, size 28x18 px (14 pairs) */
 clr d2                             /* i = 0..5 */
2:
 mov (4,sp),a1
 mov 354 * FB_PITCH + 24 * 2,d0
 add d0,a1
 mov d2,d0
 mov 38 * 2,d1
 mul d1,d0
 add d0,a1
 mov (8,sp),d1                      /* WL_TICKS */
 cmp d1,d2                          /* i < WL_TICKS ? */
 bcs 3f
 mov WL_DIM,a0
 mov (MF_CFG_THEME),d0
 cmp 2,d0
 bne 4f
 mov WL_DIM_FL,a0
 bra 4f
3:
 mov WL_GOLD,a0
 mov (MF_CFG_THEME),d0
 cmp 0,d0
 bne 17f
 mov WL_GOLD_ST,a0
 bra 4f
17:
 cmp 2,d0
 bne 4f
 mov WL_GOLD_FL,a0
4:
 mov 14,d0                          /* 28 px = 14 pairs */
 mov 18,d1                          /* 18 px tall */
 call wl_fill_rect,[d2,d3,a2,a3],24
 inc d2
 cmp WL_GOAL,d2
 bcs 2b
 ret [d2,d3,a2,a3],32

 .balign 4
wl_title_bmp:
 .incbin "wl_title.bin"
 .balign 4
wl_sub_bmp:
 .incbin "wl_sub.bin"
 .balign 4

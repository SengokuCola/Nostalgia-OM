/* Dual-channel (`ch=2` Rear TFT `0x9bb90000` & `ch=1` EVF `0x9bb88000`) private 8-bit OSD1 surface binder
 * + root-level VSC hardware plane/address gates (`.hook_vsc_osd_adr` @ 0x60211083 & `.hook_vsc_dma` @ 0x6020e7ff).
 * Stock Genifa OSD1/OSD2/OSD3 never touches hardware registers while custom UI owns the active channel. */
.section .hook_vsc_osd_adr,"ax"
 jmp vsc_osd_adr_entry               /* 5 B: replaces mov (4,sp),a0; add 24,a0; mov (a0),d2 at 0x60211083 */

.section .hook_vsc_dma,"ax"
 jmp vsc_dma_entry                   /* 5 B + 3 nop = 8 B: replaces mov d0,d3; asl2 d3; mov 0xa32dd0c8,a0 at 0x6020e7ff */
 nop
 nop
 nop

.section .fb_runtime,"ax"
.balign 4
fb_osd_channel: .long 0
.set FB_OSD_CHANNEL,fb_osd_channel+0x40000000
fb_rim_state: .space 12              /* +0 RIM_DMA, +4 RIM_BASE, +8 RIM_CH */
.set RIM_DMA,fb_rim_state+0x40000000
.set RIM_BASE,RIM_DMA+4
.set RIM_CH,RIM_DMA+8

/* Leaf helper (cold-boot safe in .fb_runtime): `call fb_vsc_ch_safe,[],0`
 *   Input:  d0 = channel (1=EVF, 2=TFT)
 *   Output: d0 = 1 if channel is safe for VSC MMIO access, 0 if stopped/inactive/wrong display.
 *   Clobbers: d0, d1, a0. Never uses CTRL3 (+0x08) bit 0 (which is 0 on real E147 silicon!). */
fb_vsc_ch_safe:
 cmp 2,d0
 beq 2f
 cmp 1,d0
 bne 0f
 /* EVF (ch=1): safe if IMG1 (0x20) is live, OR (OSD1 0x04 is on AND eye sensor != 1 TFT). */
 mov (0x9bb88060),d1
 btst 0x20,d1
 bne 1f
 btst 4,d1
 beq 0f
 movbu (EYE_WORD),d0
 cmp 1,d0
 beq 0f
 bra 1f
2:
 /* Rear TFT (ch=2): safe if IMG1 (0x20) is live, OR (OSD1 0x04 is on AND eye sensor != 2 EVF). */
 mov (0x9bb90060),d1
 btst 0x20,d1
 bne 1f
 btst 4,d1
 beq 0f
 movbu (EYE_WORD),d0
 cmp 2,d0
 beq 0f
1:
 mov 1,d0
 ret [],0
0:
 clr d0
 ret [],0

/* MENU, playback and movie mode can submit their first frame before the GUI
 * poll releases the previous HUD. Let stock submit both addresses and enables
 * immediately. Keep the darkroom's own RecView, as in sdk_surface_priority.
 * Inline at the two stock sites: no call slot, preserve d1 and the stock args. */
 .macro FB_REQUIRE_LIVE tmp, review, stock
 movbu (UI_PSW),\tmp
 cmp 2,\tmp
 bne \stock
 movhu (LG_GUI),\tmp
 cmp 0x0801,\tmp
 beq .Lfb_live\@
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),\review
 cmp 0,\review
 beq \stock
 mov (CC_REVIEW),\review
 add -1,\review
 cmp \review,\tmp
 bne \stock
 .else
 bra \stock
 .endif
.Lfb_live\@:
 .endm

/* Root Gate 1: intercepts the ONLY OSD1/2/3 DMASADR writer (`0x60210f94` @ `0x60211083`) in the 33 MB firmware.
 * While FB_OSD_CHANNEL owns `ch = (8,sp)`, stock's OSD1 canvas NEVER touches hardware register `+0x39c` (zero 1-frame flash!),
 * stock's latest buffer address is tracked in RIM_BASE for clean exit to MENU/PLAYBACK, and OSD2/OSD3 stay hardware-disabled. */
vsc_osd_adr_entry:
 mov (4,sp),a0
 add 24,a0
 mov (a0),d2                         /* displaced 5 B: d2 = stock osd1_addr */
 mov (FB_OSD_CHANNEL),d0
 cmp 0,d0
 beq 9f                              /* fast path (including cold boot): nobody owns OSD -> stock */
 mov (8,sp),d3                       /* d3 = channel (0=HDMI, 1=EVF, 2=TFT) */
 cmp d3,d0
 bne 9f
 FB_REQUIRE_LIVE d3,d0,9f
 /* CRITICAL SILICON FIX: If stock commit is shutting down ALL 6 planes (d1==0 and osd[0..2]==0),
  * NEVER force `or 4, d1`! Fall through to stock commit so vsc_set_dmaen(ch, 0) runs cleanly! */
 cmp 0,d1
 bne 11f
 mov (4,a0),d0
 or d2,d0
 mov (8,a0),d3
 or d3,d0
 cmp 0,d0
 beq 9f
11:
 /* Keep latest stock OSD1 canvas pointer in RIM_BASE so restoring to MENU/PLAYBACK is instantaneous */
 cmp 0,d2
 beq 1f
 mov d2,d0
 lsr 4,d0
 mov (RIM_DMA),d3
 cmp d3,d0
 beq 1f
 mov (RIM_CH),d3
 cmp 0,d3
 beq 10f
 mov (8,sp),a1
 cmp a1,d3
 bne 1f                              /* don't clobber the other channel's RIM_BASE */
10:
 mov d0,(RIM_BASE)
1:
 mov (RIM_DMA),d2
 cmp 0,d2
 beq 2f                              /* No custom OSD1 bound: only skip stock OSD if full-screen overlay active! */
 mov (RIM_CH),d0
 mov (8,sp),d3
 cmp d3,d0
 bne 2f
 mov 0x9bb8039c,a1                   /* OSD1DMASADR base */
 mov a2,d0                           /* ch << 15 */
 mov d2,(d0,a1)                      /* write OUR private RIM_DMA directly into hardware! */
 or 4,d1                             /* OSD1 ON (ours), OSD2 (bit 1) & OSD3 (bit 0) forced OFF */
 jmp vsc_osd_adr_skip                /* 0x6021111f -> mov (8,sp),d0; call 0x6020e7ff */
2:
 /* Safety invariant: if NO custom HUD or full-screen overlay (HUD/Filmbox/A53/Shift/Windlock) is active,
  * NEVER swallow stock OSD1/2/3 commits (prevents empty viewfinder in Standard Mode)!
  * While HUD_ACTIVE_MODE != 0, ALWAYS block stock OSD writes (zero stock UI flash!). */
 mov (HUD_ACTIVE_MODE),d0
 mov (FB_SLOT),d3
 or d3,d0
 mov (WL_NEED),d3
 or d3,d0
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d3
 or d3,d0
 .endif
 .ifdef OM3_IS_CENTER_SHIFT
 mov (S2_DNG_PROG),d3
 or d3,d0
 .endif
 cmp 0,d0
 beq 90f
 jmp vsc_osd_adr_skip                /* 0x6021111f -> mov (8,sp),d0; call 0x6020e7ff */
90:
 mov (a0),d2                         /* restore stock osd1_addr clobbered by RIM_DMA check! */
9:
 jmp vsc_osd_adr_back                /* 0x60211088 -> normal stock OSD1/2/3 commit */

/* Root Gate 2: intercepts ALL 9 callers of `vsc_set_dmaen` (`0x6020e7ff`) in the entire firmware.
 * All 9 callers verified `call 0x6020e7ff,[d2,d3],12` -> d2, d3, a0, a1 are free scratch! */
vsc_dma_entry:
 /* CRITICAL SILICON FIX: When stock writes d1 == 0 (stopping all DMA before power-gating
  * TFT or EVF during display switch / sleep!), NEVER force OSD1 ON (`or 4`)!
  * Detach this channel completely in RAM (FB_OSD_CHANNEL, RIM_DMA/CH, RIM_INKS owned flags)
  * with ZERO MMIO writes, and pass d1 = 0 untouched to hardware! */
 cmp 0,d1
 bne 12f
 mov (FB_OSD_CHANNEL),d2
 mov (RIM_CH),d3
 cmp d2,d0
 beq 11f
 cmp d3,d0
 bne vsc_dma_stock_cont              /* cold-boot fast path: neither owns this channel */
11:
 cmp d2,d0
 bne 110f
 mov d1,(FB_OSD_CHANNEL)             /* d1 == 0! */
110:
 cmp d3,d0
 bne 111f
 mov d1,(RIM_DMA)
 mov d1,(RIM_CH)
111:
 /* Clear this channel's 2 palette-owned flags in RAM so fb_rim_inks_release never writes to closed VSC! */
 mov RIM_INKS,a1
 cmp 1,d0
 beq 112f
 cmp 2,d0
 bne vsc_dma_stock_cont
 add 272,a1                          /* ch=2 (TFT) slots 2 & 3 */
112:
 mov d1,(0,a1)
 mov d1,(136,a1)
 bra vsc_dma_stock_cont
12:
 mov (FB_OSD_CHANNEL),d2
 cmp 0,d2
 beq vsc_dma_stock_cont
 cmp d2,d0
 bne vsc_dma_stock_cont
 FB_REQUIRE_LIVE d3,d2,.Lfb_stock_takeover
 jmp fb_rim_mask
.Lfb_stock_takeover:
 /* This commit supersedes the shooting mask. Revoke it here, before a
  * delayed fb_osd_restore can OR old planes into the new stock frame.
  * Keep RIM_CH for guarded canvas and palette cleanup on the GUI task. */
 clr d2
 mov d2,(FB_OSD_CHANNEL)
vsc_dma_stock_cont:
 mov d0,d3
 asl2 d3
 mov 0xa32dd0c8,a0
 jmp vsc_dma_back                    /* 0x6020e807 */

fb_rim_unpack:
 add FB_RIM_OFFSET,a0
 /* Real-silicon clock-gate guard: NEVER read TFT 0x9bb903b4 when TFT is stopped (e.g. EVF cold boot)! */
 mov (0x9bb90060),d2
 btst 0x24,d2
 beq 5f
 mov (0x9bb903b4),d2
 cmp 64,d2
 bcs 5f
 cmp 128,d2
 bhi 5f
 btst 7,d2
 beq 6f
5:
 mov 104,d2                          /* standard E147 shooting pitch (1664 B) */
6:
 mov d2,(-4,a0)
 asl 4,d2
 add -1024,d2
 mov 256,d3
 mov fb_rim_runs,a1
 mov fb_rim_words,a2
1:
 movbu (a1),d0
 cmp 0,d0
 beq 3f
 sub d0,d3
 movbu (1,a1),d1
 add 2,a1
 asl2 d1
 mov (d1,a2),d1
2:
 mov d1,(a0)
 inc4 a0
 add -1,d0
 bne 2b
 cmp 0,d3
 bne 1b
 add d2,a0
 mov 256,d3
 bra 1b
3:
 ret [d2,d3,a2,a3],20

fb_rim_mask:                         /* stock GUI DMA-enable setter (d0=ch, d1=dmaen) */
 mov d1,d3
 mov d0,d2
 call fb_rim_bind,[d2,d3,a2,a3],24
 cmp 0,d0
 beq 0f                              /* not bound: if FB_OSD_CHANNEL owns this ch (A53/Shift/Windlock), hide all stock OSD! */
 cmp 0x84,d0
 beq 1f
 and -16,d3                          /* full panel (Filmbox / Matrix): hide IMG3 + OSD2 + OSD3, keep custom OSD1 */
 or 4,d3
 bra 2f
0:
 /* SDK Invariant 3: Mask stock OSD whenever Custom HUD or A53/Shift/Windlock/Filmbox is active!
  * Only clear stale FB_OSD_CHANNEL when ALL of them are 0 (Standard Mode stock UI can NEVER be blanked!). */
 mov (FB_OSD_CHANNEL),d1
 cmp d2,d1
 bne 2f
 mov (HUD_ACTIVE_MODE),d0
 mov (FB_SLOT),d1
 or d1,d0
 mov (WL_NEED),d1
 or d1,d0
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d1
 or d1,d0
 .endif
 .ifdef OM3_IS_CENTER_SHIFT
 mov (S2_DNG_PROG),d1
 or d1,d0
 .endif
 cmp 0,d0
 beq fb_rm_clear
 mov d3,d0
 and -16,d0
 cmp 0,d0
 beq 2f                              /* NEVER truncate non-zero DMAEN to 0x00 on real silicon! */
 mov d0,d3                           /* hide IMG3 + OSD1 + OSD2 + OSD3 cleanly while IMG1/2 stay ON */
 bra 2f
fb_rm_clear:
 clr d0
 mov d0,(FB_OSD_CHANNEL)
 bra 2f
1:
 and -8,d3                           /* Live View / EVF HUD: KEEP IMG3 (0x08), hide stock OSD2 + OSD3! */
 or 4,d3
2:
 mov d3,d1
 mov d2,d0
 jmp vsc_dma_stock_cont

fb_rim_refresh:                      /* d0 = channel (1=EVF, 2=TFT) */
 mov d0,d2
 call fb_rim_bind,[d2,d3,a2,a3],24
 mov d0,d3                           /* save bind result (0, 4, 0x84) */
 mov d2,d0
 call fb_vsc_ch_safe,[],0
 cmp 0,d0
 beq 3f                              /* NEVER touch stopped/clock-gated channel DMAEN! */
 mov d2,d1
 asl 15,d1
 add 0x9bb80060,d1
 mov d1,a0
 mov (a0),d1
 cmp 0,d3
 beq 0f
 cmp 0x84,d3
 beq 1f
 and -16,d1
 or 4,d1
 bra 2f
0:
 mov (FB_OSD_CHANNEL),d3
 cmp d2,d3
 bne 3f
 mov d1,d0
 and -16,d0
 cmp 0,d0
 beq 3f                              /* NEVER write 0x00 to a live VSC DMAEN register! */
 mov d0,d1                           /* Darkroom / Shift / Windlock: hide stock OSD while IMG1/2 stay ON */
 bra 2f
1:
 and -8,d1
 or 4,d1
2:
 mov d1,(a0)
3:
 ret [d2,d3],12

/* fb_rim_bind: `call fb_rim_bind,[d2,d3,a2,a3],24`, d0 = channel (1=EVF, 2=TFT)
 * Returns d0 = 0 (released), 4 (bound, hide IMG3), or 0x84 (bound, keep IMG3 AF box). */
fb_rim_bind:
 mov d0,(4,sp)                       /* target channel (1 or 2) */
 cmp 1,d0
 beq 1f
 cmp 2,d0
 bne fb_rb_fail
1:
 /* Check if either Film Box (on ch=2) or HUD_ACTIVE_MODE (ONLY on ch == HUD_PAINTED_CH!) wants OSD1 */
 mov (FB_SLOT),d1
 cmp 0,d1
 bne 2f
 mov (HUD_ACTIVE_MODE),d1
 cmp 0,d1
 beq fb_rb_fail
 mov (HUD_PAINTED_CH),d1
 cmp d0,d1                           /* CRITICAL: NEVER bind an EVF-painted canvas to TFT or vice versa! */
 bne fb_rb_fail
 bra 3f
2:
 cmp 2,d0                            /* Film Box is Rear TFT (ch=2) only */
 bne fb_rb_fail
3:
 mov (FB_PAGES),a2
 cmp 0,a2
 beq fb_rb_fail

 mov d0,d1
 asl 15,d1
 add 0x9bb80000,d1
 mov d1,a3                           /* a3 = 0x9bb88000 (EVF) or 0x9bb90000 (TFT) */

 /* Validate VSC channel is active/safe (DMAEN + EYE_WORD, never CTRL3 bit 0!) and OSD1 format/stride
  * BEFORE touching RIM_CH so an inactive/shutting-down channel is NEVER bound or touched! */
 call fb_vsc_ch_safe,[],0
 cmp 0,d0
 beq fb_rb_fail
 mov (4,sp),d0
 mov (0x40c,a3),d1
 and 15,d1
 cmp 1,d1
 bne fb_rb_fail
 /* Real OM-3 EVF hardware sets OSD1PLANC (+0x62c) to 0x4C (not 0x100/0x10f)! Accept any non-zero plane alpha. */
 mov (0x62c,a3),d1
 cmp 0,d1
 beq fb_rb_fail
45:
 mov (0x420,a3),d1
 exthu d1
 cmp 2,d0
 bne 5f
 cmp 900,d1
 bne fb_rb_fail
 bra 6f
5:
 cmp 800,d1                          /* Real EVF may be 800..1024 depending on aspect/fps */
 bcs fb_rb_fail
6:
 mov a2,a0
 add FB_RIM_OFFSET,a0
 mov (-4,a0),d1
 mov (0x3b4,a3),d2
 cmp d2,d1
 bne fb_rb_fail

 /* Target channel is valid: if currently bound to the OTHER channel, release it first! */
 mov (RIM_DMA),d1
 cmp 0,d1
 beq 61f
 mov (RIM_CH),d1
 cmp d0,d1
 beq 61f
 call fb_rim_release,[d2,d3,a2,a3],20
 mov (4,sp),d0
 mov d0,d1
 asl 15,d1
 add 0x9bb80000,d1
 mov d1,a3
 mov (FB_PAGES),a2
61:
 add FB_RIM_OFFSET,a2

 /* Upload 32-entry OSD1 palette for (channel d0, active mode/theme) */
 mov (4,sp),d0
 call fb_rim_inks,[d2,d3,a2,a3],32

 mov a2,d2
 lsr 4,d2
 mov (0x39c,a3),d0
 cmp d2,d0
 beq 71f
 mov d0,(RIM_BASE)
 mov d2,(0x39c,a3)
71:
 mov d2,(RIM_DMA)
 mov (4,sp),d0
 mov d0,(RIM_CH)
7:
 mov 4,d0                            /* default: hide IMG3 (Film Box / Matrix) */
 mov (FB_SLOT),d1
 cmp 0,d1
 bne 8f
 mov (UI_MATRIX_OPEN),d1
 cmp 0,d1
 bne 8f
 mov 0x84,d0                         /* Live View / EVF HUD: keep IMG3 AF focus frame! */
8:
 ret [d2,d3,a2,a3],24

fb_rb_fail:
 /* NEVER tear down an active custom HUD binding on a 1-frame transient VSC glitch (e.g. stock writing 0x62c=0
  * during a layer update)! Only release when HUD/Filmbox no longer wants this channel (MENU/PLAYBACK/Standard). */
 mov (RIM_CH),d0
 mov (4,sp),d1
 cmp d0,d1
 bne 9f
 mov (HUD_ACTIVE_MODE),d0
 cmp 0,d0
 beq 81f
 mov (HUD_PAINTED_CH),d0
 cmp d1,d0
 beq 9f                              /* still actively owning this channel: hold binding, zero stock flash! */
81:
 call fb_rim_release,[d2,d3,a2,a3],20
9:
 clr d0
 ret [d2,d3,a2,a3],24

fb_rim_release:
 mov (RIM_DMA),d2
 cmp 0,d2
 beq 25f
 mov (RIM_CH),d0
 cmp 1,d0
 bcs 2f
 cmp 2,d0
 bhi 2f
 mov d0,d3
 call fb_vsc_ch_safe,[],0
 cmp 0,d0
 beq 2f                              /* channel closed/other display: skip MMIO write safely! */
 mov d3,d0
 asl 15,d0
 add 0x9bb80000,d0
 mov d0,a3
 mov (0x39c,a3),d0
 cmp d2,d0
 bne 2f
 mov (0x60,a3),d0
 mov d0,d1
 and -5,d1
 cmp d1,d0
 beq 21f                             /* already off: only detach our canvas */
 cmp 0,d1
 beq 21f                             /* NEVER momentarily write 0x00 to DMAEN if OSD1 was the only active plane! */
 mov d1,(0x60,a3)
21:
 mov (RIM_BASE),d1
 mov d1,(0x39c,a3)
 /* Re-enable OSD1 only if we just turned it off. Stock may have disabled
  * the plane without supplying a new canvas. */
 btst 4,d0
 beq 2f
 mov (0x60,a3),d0
 or 4,d0
 mov d0,(0x60,a3)
2:
 clr d0
 mov d0,(RIM_DMA)
 mov d0,(RIM_CH)
25:
 call fb_rim_inks_release,[d2,d3,a2,a3],24
3:
 ret [d2,d3,a2,a3],20

fb_rim_scanning:
 mov (FB_PAGES),d0
 add FB_RIM_OFFSET,d0
 lsr 4,d0
 /* Check both Rear TFT (0x9bb90000) and EVF (0x9bb88000) pending + latched OSD1_DMASADR;
  * skip +0x2060 latched shadow regs whenever channel DMAEN (+0x60) == 0 (stopped/clock-gated)! */
 mov (0x9bb90060),d1
 cmp 0,d1
 beq 2f
 btst 4,d1
 beq 1f
 mov (0x9bb9039c),d1
 cmp d1,d0
 beq 4f
1:
 mov (0x9bb92060),d1
 btst 4,d1
 beq 2f
 mov (0x9bb9239c),d1
 cmp d1,d0
 beq 4f
2:
 mov (0x9bb88060),d1
 cmp 0,d1
 beq 5f
 btst 4,d1
 beq 3f
 mov (0x9bb8839c),d1
 cmp d1,d0
 beq 4f
3:
 mov (0x9bb8a060),d1
 btst 4,d1
 beq 5f
 mov (0x9bb8a39c),d1
 cmp d1,d0
 bne 5f
4:
 mov 1,d0
 ret [],0
5:
 clr d0
 ret [],0

.section .ext13,"ax"
.balign 4
/* Per-channel x 2-bank palette backup: ch=1 (0..263), ch=2 (264..527), each bank = {owned, prev[32], pal_ptr_used} (136 B) */
fb_rim_inks_state: .space 4 * 136
.set RIM_INKS,fb_rim_inks_state+0x40000000

/* fb_select_osd_pal: returns a0 = 32-word VSC OSD1 palette for current mode */
fb_select_osd_pal:
 mov (FB_SLOT),d1
 cmp 0,d1
 bne 2f
 mov hud_pal_leica,a0
 ret [],0
2:
 mov (MF_CFG_THEME),d1
 mov fb_rim_palette,a0
 cmp 0,d1
 bne 4f
 mov fb_rim_palette_stock,a0
4:
 ret [],0

/* fb_rim_inks: `call fb_rim_inks,[d2,d3,a2,a3],32`, d0 = channel (1=EVF, 2=TFT)
 * SDK Invariant 2: ALWAYS sync BOTH hardware palette banks (+0x44c0 and +0x48c0)
 * atomically so stock Genifa flipping bank 0 <-> 1 can NEVER flash stock purple! */
fb_rim_inks:
 mov d0,(4,sp)                       /* save channel (1=EVF, 2=TFT) */
 /* SDK Invariant 1: verify channel is active/safe (DMAEN + EYE_WORD) before touching palette RAM */
 call fb_vsc_ch_safe,[],0
 cmp 0,d0
 beq 5f
 call fb_select_osd_pal,[],0         /* a0 = desired 32-entry palette */
 mov a0,(8,sp)                       /* save desired palette ptr */

 /* Sync Bank 0 (+0x44c0) */
 mov (4,sp),d0
 mov 0,d1
 mov (8,sp),a0
 call fb_rim_inks_bank,[d2,d3,a2,a3],24

 /* Sync Bank 1 (+0x48c0) */
 mov (4,sp),d0
 mov 1,d1
 mov (8,sp),a0
 call fb_rim_inks_bank,[d2,d3,a2,a3],24
5:
 ret [d2,d3,a2,a3],32

/* fb_rim_inks_bank: `call fb_rim_inks_bank,[d2,d3,a2,a3],24`
 *   d0 = channel (1=EVF, 2=TFT), d1 = bank (0 or 1), a0 = desired 32-entry palette */
fb_rim_inks_bank:
 mov a0,(4,sp)                       /* desired palette */
 mov d0,d2
 add -1,d2                           /* 0 for EVF, 1 for TFT */
 mov 272,d3
 mulu d3,d2
 mov RIM_INKS,a2
 add d2,a2
 mov d0,d3
 asl 15,d3
 add 0x9bb844c0,d3                   /* ch=1 -> 0x9bb8c4c0, ch=2 -> 0x9bb944c0 */
 cmp 0,d1
 beq 1f
 add 136,a2
 add 0x400,d3
1:
 mov d3,a3                           /* hardware palette bank base */
 mov (a2),d3                         /* owned flag */
 cmp 0,d3
 beq 2f
 mov (132,a2),d0                     /* last uploaded palette pointer */
 mov (4,sp),a0
 cmp a0,d0
 bne 25f                             /* switching between two of our palettes: keep original stock backup! */
 /* Check first & last entry to detect stock Genifa overwrite */
 mov (a3),d0
 mov (a0),d1
 cmp d1,d0
 bne 26f
 mov (124,a3),d0
 mov (124,a0),d1
 cmp d1,d0
 beq 5f
26:
 /* Stock Genifa overwrote palette while we still own it: re-apply our palette without clobbering backup! */
 bra 25f
2:
 /* First-time capture of stock palette into backup slot */
 mov 1,d0
 mov d0,(a2)
 mov a2,a1
 add 4,a1
 mov a3,a0
 mov 32,d2
21:
 mov (a0),d0
 mov d0,(a1)
 inc4 a0
 inc4 a1
 add -1,d2
 bne 21b
25:
 mov (4,sp),a0
 mov a0,(132,a2)
 mov 32,d2
3:
 mov (a0),d1
 mov d1,(a3)
 inc4 a3
 inc4 a0
 add -1,d2
 bne 3b
5:
 ret [d2,d3,a2,a3],24

fb_rim_inks_release:
 /* Release all 4 slots (ch=1 bank0/1, ch=2 bank0/1) with SDK Invariant 1 active-channel check */
 mov RIM_INKS,a2
 clr d3                              /* slot 0..3 */
1:
 mov (a2),d0
 cmp 0,d0
 beq 4f
 clr d0
 mov d0,(a2)
 /* Check whether this slot's VSC channel is active/safe (DMAEN + EYE_WORD) before touching palette RAM! */
 mov 1,d0
 cmp 2,d3
 bcs 15f
 mov 2,d0
15:
 call fb_vsc_ch_safe,[],0
 cmp 0,d0
 beq 4f                              /* channel powered off/inactive: skip MMIO write safely! */
 /* Compute hardware palette base for slot d3: 0=0x9bb8c4c0, 1=0x9bb8c8c0, 2=0x9bb944c0, 3=0x9bb948c0 */
 mov 0x9bb8c4c0,a0
 cmp 0,d3
 beq 2f
 mov 0x9bb8c8c0,a0
 cmp 1,d3
 beq 2f
 mov 0x9bb944c0,a0
 cmp 2,d3
 beq 2f
 mov 0x9bb948c0,a0
2:
 mov a2,a1
 add 4,a1
 mov (132,a2),a3                     /* palette ptr we uploaded */
 mov 32,d2
3:
 mov (a0),d0
 cmp 0,a3
 beq 31f
 mov (a3),d1
 inc4 a3
 cmp d1,d0
 bne 32f
31:
 mov (a1),d0
 mov d0,(a0)
32:
 inc4 a1
 inc4 a0
 add -1,d2
 bne 3b
4:
 add 136,a2
 inc d3
 cmp 4,d3
 bcs 1b
 ret [d2,d3,a2,a3],24

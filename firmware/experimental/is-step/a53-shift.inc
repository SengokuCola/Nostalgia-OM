/* ============================================================================
 * OM-3 v0.5.0 — MN10300 <-> Cortex-A53 64-bit Zero-Pool-0 ORF Streaming Bridge
 *
 * Reuses the real-hardware-proven Compute-Only A53 channel (a53_bench.inc):
 *   - ZERO Pool-0 allocation during capture (zero shutter/CIC deadlock!).
 *   - After burst finishes (in lg_wk), waits for camera's 4 (or 3 XPan) .ORF
 *     files to register in DCF, then streams each .ORF one by one through
 *     Pool-3 canvas+4096 into A53 RAM via the S2V2 handshake.
 *   - Keeps A53 warm & /tmp/s2 unpacked across consecutive Shift bursts!
 *   - Polls live ctrl->prog (16..44%) onto S2_DNG_PROG progress bar.
 *   - Returns d0 = 1 on "S2OK", d0 = 0 on any failure.
 * ============================================================================ */
.section .ext13,"ax"
.balign 4

.set S2_CTRL_OFF,    56756224          /* 0x03620000: 4 KB aligned top of 56.76 MB canvas */
.set S2_A53_DAT_OFF, S2_STRIP_OFF      /* 64 KB staging for S2SHIFT.DAT */
.set S2_A53_CMD_OFF, S2_STRIP_OFF + 65536 /* 4 KB Port 14 command staging */
.set S2_A53_DAT_MAX, 65536
.set S2_ORF_MAX_RD,  54525952          /* 52 MiB max single ORF staging read */
.set S2_V21_MAGIC,   0x31563253        /* "S2V1" (legacy) */
.set S2_V21_MAGIC2,  0x32563253        /* "S2V2" (Zero-Pool-0 ORF streaming) */
.set S2_V21_OK,      0x4b4f3253        /* "S2OK" */

s2_raw_rows:     .long 0, 0, 0, 0      /* legacy */
s2_orf_pre_cnt:  .long 0               /* dcffnode_count(0) captured while idle before burst */
s2_a53_avail:    .long 0               /* 0=unknown, 1=S2SHIFT.DAT present, -1=absent */
s2_a53_loaded:   .long 0               /* 1=/tmp/s2/s2shift64 already unpacked on warm A53 */
s2_a53_c1_done:  .long 0               /* CPU 1 worker completion flag */
s2_a53_dat_len:  .long 0               /* bytes read from S2SHIFT.DAT */
s2_a53_ctrl_mn:  .long 0               /* MN uncached addr of S2V2 control block */
s2_a53_dat_uc:   .long 0               /* MN uncached addr of staged S2SHIFT.DAT */
s2_a53_cmd_buf:  .long 0               /* MN cached addr of 4 KB Port 14 cmd buffer */
s2_a53_rep_len:  .long 0               /* bytes captured from Port 47 A53 report */
s2_a53_jpg_len:  .long 0               /* A53-encoded preview JPEG bytes (0 = MN encodes) */
s2_a53_jpg_off:  .long S2_STRIP_OFF    /* preview JPEG offset from canvas */
s2_a53_jpg_w:    .long 0               /* upright preview JPEG width (0 = MN default) */
s2_a53_jpg_h:    .long 0               /* upright preview JPEG height (0 = MN default) */
s2_a53_rep_buf:  .space 128, 0         /* 1-line A53 report ("S2OK ..." / "S2ERR:...") */

s2_a53_dat_path: .asciz "C:\\OM3MOD\\S2SHIFT.DAT"
.balign 4
s2_a53_rep_path: .asciz "C:\\OM3MOD\\S2A53.TXT"
.balign 4
s2_orf_mrd:      .asciz "rd"
.balign 4
.balign 4
s2_orf_tpl:      .asciz "C:\\DCIM\\299OMSYS\\P2990001.ORF"
.balign 4
s2_a53_hex:      .ascii "0123456789abcdef"
s2_a53_echo:     .asciz ":cc echo -n '"
s2_a53_f1:       .asciz "' >/tmp/s2.s"
s2_a53_fa:       .asciz "' >>/tmp/s2.s"
s2_a53_unpack:   .asciz ":cc rm -rf /tmp/s2 && mkdir /tmp/s2 && tr jkvw '\\045\\047\\012\\134' </tmp/s2.s >/tmp/s2.uu && uudecode /tmp/s2.uu && zcat /tmp/s2.gz | tar -xf - -C /tmp/s2 && /tmp/s2/s2shift64 "
s2_a53_run_warm: .asciz ":cc /tmp/s2/s2shift64 "
s2_a53_post:     .asciz " >/tmp/s2rep.txt 2>&1; /tmp/s2/a53send /tmp/s2rep.txt"
.balign 4

/* Probe C:\OM3MOD\S2SHIFT.DAT once; returns d0 = 1 if available, 0 otherwise. */
s2_a53_check_avail:
 mov (s2_a53_avail+0x40000000),d0
 cmp 0,d0
 bne 2f
 mov s2_a53_dat_path,a0
 mov s2_dng_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq 1f
 call fclose,[d2,a2,a3],16
 mov 1,d0
 mov d0,(s2_a53_avail+0x40000000)
 ret [],4
1:
 mov -1,d0
 mov d0,(s2_a53_avail+0x40000000)
 clr d0
 ret [],4
2:
 cmp 1,d0
 beq 3f
 clr d0
 ret [],4
3:
 mov 1,d0
 ret [],4

/* s2_orf_fmt_path: format "C:\DCIM\NNNOMSYS\PNNNMMMM.ORF" for 1-based fnode index d0 into [a0].
 * Returns d0 = file_num (1..9999) on success, 0 on failure. Frame = 32. */
s2_orf_fmt_path:
 mov a0,a2
 mov d0,d1                         /* index (1-based) */
 clr d0                            /* media = 0 */
 call dcffnode_get,[d2,d3,a2,a3],36
 cmp 0,a0
 beq .Lofp_fail
 movhu (38,a0),d3                  /* file_num (1..9999) */
 cmp 1,d3
 bcs .Lofp_fail
 mov (8,a0),a1                     /* dnode */
 mov 100,d2
 cmp 0,a1
 beq 1f
 movhu (22,a1),d0                  /* dir_num (100..999) */
 cmp 100,d0
 bcs 1f
 cmp 1000,d0
 bcc 1f
 mov d0,d2
1:
 mov a2,a0
 mov s2_orf_tpl,a1
 mov 32,d1
 call ub_cpy,[],0
 /* Format 3-digit dir_num (d2) into a2[8..10] and a2[18..20] */
 mov d2,d0
 mov 100,d1; ext d0; div d1,d0; mov mdr,d1; add 48,d0
 movbu d0,(8,a2); movbu d0,(18,a2)
 mov d1,d0
 mov 10,d1; ext d0; div d1,d0; mov mdr,d1; add 48,d0
 movbu d0,(9,a2); movbu d0,(19,a2)
 add 48,d1
 movbu d1,(10,a2); movbu d1,(20,a2)
 /* Format 4-digit file_num (d3) into a2[21..24] */
 mov d3,d0
 mov 1000,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0; movbu d0,(21,a2)
 mov d2,d0
 mov 100,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0; movbu d0,(22,a2)
 mov d2,d0
 mov 10,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0; movbu d0,(23,a2)
 add 48,d2; movbu d2,(24,a2)
 mov d3,d0
 ret [d2,d3,a2,a3],32
.Lofp_fail:
 clr d0
 ret [d2,d3,a2,a3],32

/* String copy helper: a0=src, a1=dst -> advances a1 to NUL */
s2_a53_pstr:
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

/* 8-char lowercase hex formatter: d0=val, a1=dst -> advances a1 by 8 */
s2_a53_phex8:
 mov 8,d2
 mov d0,d3
 mov s2_a53_hex,a0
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

/* Send one Port 14 command string (a0=str, d0=len) from MN CPU 1. Frame=64. */
s2_a53_run_cmd:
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

/* MN CPU 1 worker dispatched via a53_cpu_rpc */
s2_a53_cpu1_worker:
 movm [d2,d3,a2,a3],(sp)
 add -48,sp

 /* If already loaded on warm A53, skip heartbeat & upload! */
 mov (s2_a53_loaded+0x40000000),d0
 cmp 1,d0
 beq .Lc1_exec_warm

 /* 4x Port 32 Heartbeat to confirm ISC link is live */
 mov 4,d3
10:
 clr d0
 mov d0,(4,sp)
 mov 4,d0
 mov 32,d1
 mov 0,a0
 mov 0,a1
 call a53_isc_send,[d2],12
 cmp 0,d0
 blt .Lc1_done
 mov 32,d0
 mov 0,a0
 clr d1
 call a53_isc_recv,[],4
 cmp 0,d0
 blt .Lc1_done
 add -1,d3
 bne 10b

 /* Upload S2SHIFT.DAT in 3072-byte chunks to /tmp/s2.s */
 mov (s2_a53_dat_len+0x40000000),d0
 cmp 0,d0
 beq .Lc1_done
 clr d0
 mov d0,(12,sp)                    /* offset */
 mov (s2_a53_dat_len+0x40000000),d0
 mov d0,(16,sp)                    /* remaining */
20:
 mov (16,sp),d3
 cmp 3072,d3
 bls 21f
 mov 3072,d3
21:
 mov (s2_a53_cmd_buf+0x40000000),a1
 mov s2_a53_echo,a0
 call s2_a53_pstr,[],0
 mov (s2_a53_dat_uc+0x40000000),a0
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
 mov s2_a53_f1,a0
 bra 27f
26:
 mov s2_a53_fa,a0
27:
 call s2_a53_pstr,[],0
 clr d0
 movbu d0,(0,a1)
 mov a1,d0
 mov (s2_a53_cmd_buf+0x40000000),a0
 sub a0,d0
 call s2_a53_run_cmd,[d2,d3,a2,a3],64
 cmp 0,d0
 blt .Lc1_done
 mov (12,sp),d0
 add d3,d0
 mov d0,(12,sp)
 mov (16,sp),d0
 sub d3,d0
 mov d0,(16,sp)
 cmp 0,d0
 bne 20b

 /* Unpack + Execute s2shift64 <CTRL_MN_HEX> */
 mov (s2_a53_cmd_buf+0x40000000),a1
 mov s2_a53_unpack,a0
 bra .Lc1_fmt_exec

.Lc1_exec_warm:
 mov (s2_a53_cmd_buf+0x40000000),a1
 mov s2_a53_run_warm,a0

.Lc1_fmt_exec:
 call s2_a53_pstr,[],0
 mov (s2_a53_ctrl_mn+0x40000000),d0
 call s2_a53_phex8,[d2,d3],16
 mov s2_a53_post,a0
 call s2_a53_pstr,[],0
 clr d0
 movbu d0,(0,a1)
 mov a1,d0
 mov (s2_a53_cmd_buf+0x40000000),a0
 sub a0,d0
 call s2_a53_run_cmd,[d2,d3,a2,a3],64
 cmp 0,d0
 blt .Lc1_done
 mov 1,d0
 mov d0,(s2_a53_loaded+0x40000000)

 /* Drain Port 47 handle cleanly (up to 25 x 20ms) — MUST use [d2],24! */
 clr d0
 mov d0,(s2_a53_rep_len+0x40000000)
 mov 25,d3
30:
 mov 47,d0
 mov sp,a0
 add 20,a0
 mov 24,d1
 call a53_isc_poll,[d2],24
 cmp 0,d0
 bge 32f
 mov 20,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 add -1,d3
 bne 30b
 bra .Lc1_done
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
 cmp 0x52333541,d0                 /* "A53R" */
 bne 37f
 mov (4,a2),d2
 cmp 124,d2
 bls 34f
 mov 124,d2
34:
 mov d2,(s2_a53_rep_len+0x40000000)
 cmp 0,d2
 beq 37f
 mov a2,a0
 add 16,a0
 mov s2_a53_rep_buf+0x40000000,a1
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

.Lc1_done:
 mov 1,d0
 mov d0,(s2_a53_c1_done+0x40000000)
 call FLUSH,[d2,d3],16
 ret [d2,d3,a2,a3],64

/* s2_a53_run_v21 (v0.5.0 Zero-Pool-0 ORF Streaming):
 * Called from lg_wk (s2_dng_flush) with a2 = cached canvas base.
 * Returns d0 = 1 if A53 succeeded ("S2OK"), d0 = 0 on failure.
 * Frame = 96 (locals 0..79, saved regs 80..95):
 *   (12,sp) = ctrl uncached ptr
 *   (16,sp) = orf_cnt (4 for 4-corner, 2 for XPan)
 *   (20,sp) = base_idx (1-based fnode index of Frame 0)
 *   (24,sp) = loop k (0..orf_cnt-1)
 *   (28,sp) = FILE* / total_read
 *   (32,sp) = cur_dst (for chunked fread)
 *   (36,sp) = rem_max
 *   (40..71,sp) = 32-byte ORF path buffer */
s2_a53_run_v21:
 mov (s2_dng_raw_buf+0x40000000),d0
 cmp 0,d0
 beq .La53_fail
 mov d0,a3                         /* a3 = uncached canvas_raw */

 /* Determine required DCF count: pre_cnt + 4 (4-corner) or pre_cnt + 3 (XPan) */
 mov (s2_dng_mode+0x40000000),d0
 mov 4,d1
 mov 4,d2
 cmp 1,d0
 bne 101f
 mov 2,d1                          /* XPan streams 2 ORFs (F0, F2) */
 mov 3,d2                          /* Wait for at least 3 DCF entries (F0, F1, F2) */
101:
 mov d1,(16,sp)                    /* orf_cnt */
 mov (s2_orf_pre_cnt+0x40000000),d3
 add d2,d3                         /* target dcffnode_count */

 /* Wait up to 6s (60 x 100ms) for camera to finish flushing ORFs into DCF */
 mov 10,d0
 mov d0,(S2_DNG_PROG)
 mov 60,d2
102:
 clr d0
 call dcffnode_count,[d2,d3,a2],24
 cmp d3,d0
 bcc 103f
 mov 100,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 add -1,d2
 bne 102b
 /* Timeout: still try if current count >= orf_cnt (e.g. pre_cnt was stale) */
 clr d0
 call dcffnode_count,[d2,d3,a2],24
 mov (16,sp),d1
 cmp d1,d0
 bcs .La53_fail
 /* Fallback base_idx = count - need_n + 1 */
 mov (s2_dng_mode+0x40000000),d1
 mov 4,d2
 cmp 1,d1
 bne 1021f
 mov 3,d2
1021:
 sub d2,d0
 inc d0
 mov d0,(20,sp)
 bra 104f
103:
 mov (s2_orf_pre_cnt+0x40000000),d0
 inc d0
 mov d0,(20,sp)                    /* base_idx = pre_cnt + 1 */
104:
 /* Small 200ms settle delay so FAT32 directory & file close are 100% committed */
 mov 200,d0
 call sdl_dly_tsk,[d2,a2,a3],16

 /* Stage S2SHIFT.DAT if not already loaded on warm A53 */
 movbu (0xa32a8749),d0
 cmp 0,d0
 bne 1f
 clr d0
 mov d0,(s2_a53_loaded+0x40000000)
1:
 mov a2,d0
 add S2_A53_CMD_OFF,d0
 mov d0,(s2_a53_cmd_buf+0x40000000)
 mov a3,d0
 add S2_A53_DAT_OFF,d0
 mov d0,(s2_a53_dat_uc+0x40000000)
 mov (s2_a53_loaded+0x40000000),d0
 cmp 1,d0
 beq 2f
 mov s2_a53_dat_path,a0
 mov s2_dng_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq .La53_fail
 mov a0,d2                         /* FILE* */
 mov a2,a0
 add S2_A53_DAT_OFF,a0
 mov 1,d0
 mov S2_A53_DAT_MAX,d1
 mov d2,a1
 call fread,[d2,d3,a2,a3],24
 mov d0,(s2_a53_dat_len+0x40000000)
 mov d2,a0
 call fclose,[d2,a2,a3],16
 mov (s2_a53_dat_len+0x40000000),d0
 cmp 0,d0
 beq .La53_fail
2:
 /* Populate 128-byte S2V2 control block at a3 + S2_CTRL_OFF (uncached!) */
 mov a3,a0
 add S2_CTRL_OFF,a0
 mov a0,(s2_a53_ctrl_mn+0x40000000)
 mov a0,(12,sp)                    /* save ctrl uncached ptr */
 clr d0
 mov 32,d1
21:
 mov d0,(0,a0)
 add 4,a0
 add -1,d1
 bne 21b
 mov (12,sp),a0
 mov S2_V21_MAGIC2,d0
 mov d0,(0,a0)                     /* ctrl[0]  = "S2V2" */
 mov (s2_dng_mode+0x40000000),d0
 mov d0,(4,a0)                     /* ctrl[1]  = mode (1/2) */
 mov a3,d0
 mov d0,(8,a0)                     /* ctrl[2]  = canvas_mn */
 mov (s2_live_rg+0x40000000),d0;   mov d0,(44,a0)
 mov (s2_live_bg+0x40000000),d0;   mov d0,(48,a0)
 mov 255,d0;                       mov d0,(52,a0)
 mov 15,d0;                        mov d0,(56,a0)
 mov (16,sp),d0;                   mov d0,(112,a0) /* ctrl[28] = orf_cnt (4 or 2) */
 call FLUSH,[d2,d3],16

 /* Power ON Cortex-A53 Compute-Only (cmd=1, NO Wi-Fi) if not already warm */
 movbu (0xa32a8749),d0
 cmp 0,d0
 bne 3f
 mov 12,d0
 mov d0,(S2_DNG_PROG)
 movhu (a53_pwr_qid),d0
 exth d0
 mov 1,d1
 mov 0,a0
 call a53_pwr_sync,[d2,d3,a2,a3],72
 movbu (0xa32a8749),d0
 cmp 0,d0
 beq .La53_fail
3:
 mov 15,d0
 mov d0,(S2_DNG_PROG)
 clr d0
 mov d0,(s2_a53_c1_done+0x40000000)
 call FLUSH,[d2,d3],16
 mov 1,d0
 mov s2_a53_cpu1_worker,a0
 mov 0,a1
 call a53_cpu_rpc,[d2,d3,a2,a3],56
 cmp 0,d0
 bne .La53_fail

 /* ========================================================================
  * Stream each .ORF (k = 0..orf_cnt-1) from SD -> canvas+4096 -> A53 RAM!
  * ======================================================================== */
 clr d0
 mov d0,(24,sp)                    /* k = 0 */
.Lorf_loop:
 mov (24,sp),d0
 mov (16,sp),d1
 cmp d1,d0
 bcc .Lorf_wait_done

 /* Compute 1-based fnode index: base_idx + k (or base_idx + 2*k for XPan) */
 mov (s2_dng_mode+0x40000000),d1
 cmp 1,d1
 bne 31f
 asl 1,d0                          /* XPan: k=0 -> +0 (Left), k=1 -> +2 (Right) */
31:
 mov (20,sp),d1
 add d1,d0
 mov sp,a0
 add 40,a0
 call s2_orf_fmt_path,[d2,d3,a2,a3],32
 cmp 0,d0
 beq .Lorf_abort

 /* Open .ORF with Direct-DMA "rd" (fallback "r") into UNCACHED canvas+4096 in 1 MB chunks! */
 mov sp,a0
 add 40,a0
 mov s2_orf_mrd,a1
 call fopen,[],4
 cmp 0,a0
 bne 315f
 mov sp,a0
 add 40,a0
 mov s2_dng_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq .Lorf_abort
315:
 mov a0,(28,sp)                    /* FILE* */
 mov (s2_dng_raw_buf+0x40000000),d0 /* UNCACHED Pool-3 ptr (0xae...): zero MN cache pollution! */
 add S2_DNG_HDR,d0
 mov d0,(32,sp)                    /* cur_dst (uncached) */
 mov S2_ORF_MAX_RD,d0
 mov d0,(36,sp)                    /* rem_max */
 mov (12,sp),a0
 clr d3                            /* total_read = 0 */
 mov d3,(108,a0)                   /* ctrl->orf_len = 0 (streaming avail bytes) */
.Lorf_rd:
 mov (36,sp),d1
 cmp 0,d1
 beq .Lorf_rd_end
 mov 1048576,d0                    /* 1 MB Direct-DMA chunk -> full UHS-II burst + wakes A53! */
 cmp d0,d1
 bls 32f
 mov d0,d1
32:
 mov (32,sp),a0
 mov 1,d0
 mov (28,sp),a1
 call fread,[d2,d3,a2,a3],24
 cmp 0,d0
 beq .Lorf_rd_end
 add d0,d3
 mov (32,sp),a0
 add d0,a0
 mov a0,(32,sp)
 mov (36,sp),d1
 sub d0,d1
 mov d1,(36,sp)
 /* Uncached DMA target already landed in DRAM — publish live avail bytes + orf_req = k+1! */
 mov (12,sp),a0
 mov d3,(108,a0)                   /* ctrl->orf_len = total_read so far */
 mov (24,sp),d0
 inc d0
 mov d0,(100,a0)                   /* ctrl->orf_req = k+1 (idempotent wake on chunk 1!) */
 bra .Lorf_rd
.Lorf_rd_end:
 mov (28,sp),a0
 call fclose,[d2,a2,a3],16
 cmp 65536,d3
 bcs .Lorf_abort                   /* < 64 KB -> invalid/missing ORF */

 /* Mark ORF EOF (bit 31 = 0x80000000) so A53 knows stream is 100% complete! */
 call FLUSH,[d2,d3],16
 mov (12,sp),a0
 mov d3,d0
 or 0x80000000,d0
 mov d0,(108,a0)                   /* ctrl->orf_len = total_read | EOF */
 mov (24,sp),d0
 inc d0                            /* want = k + 1 */
 mov d0,(100,a0)                   /* ctrl->orf_req = k + 1 */

 /* Wait up to 15s (750 x 20ms) for A53 to copy strip & set ctrl->orf_ack = k+1 */
 mov 750,d2
.Lorf_ack_wait:
 mov (12,sp),a0
 mov (104,a0),d1                   /* ctrl->orf_ack */
 mov (24,sp),d0
 inc d0
 cmp d0,d1
 beq .Lorf_next
 cmp 0xff,d1
 beq .Lorf_abort
 mov (s2_a53_c1_done+0x40000000),d0
 cmp 0,d0
 bne 5f                            /* A53 exited early -> write S2A53.TXT & log status */
 mov 20,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 add -1,d2
 bne .Lorf_ack_wait
 bra .Lorf_abort

.Lorf_next:
 mov (24,sp),d0
 inc d0
 mov d0,(24,sp)
 add 15,d0
 mov d0,(S2_DNG_PROG)              /* 16..19% during ORF streaming */
 bra .Lorf_loop

.Lorf_abort:
 mov (12,sp),a0
 mov 0xff,d0
 mov d0,(100,a0)                   /* tell A53 to exit cleanly */
 /* Wait briefly (up to 2s) for CPU1 worker to finish so we don't leak it */
 mov 40,d2
.Lorf_ab_w:
 mov (s2_a53_c1_done+0x40000000),d0
 cmp 0,d0
 bne .La53_fail
 mov 50,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 add -1,d2
 bne .Lorf_ab_w
 bra .La53_fail

 /* All ORFs transferred! Wait up to 30s (1500 x 20ms) for A53 fusion ("S2OK") */
.Lorf_wait_done:
 mov 1500,d2
4:
 mov (12,sp),a0
 mov (56,a0),d0                    /* ctrl->prog */
 cmp 16,d0
 bcs 41f
 cmp 44,d0
 bhi 41f
 mov d0,(S2_DNG_PROG)
41:
 mov (s2_a53_c1_done+0x40000000),d0
 cmp 0,d0
 bne 5f
 mov 20,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 add -1,d2
 bne 4b
 bra .La53_fail
5:
 call FLUSH,[d2,d3],16             /* invalidate MN L1 D-cache to see A53's 56.6 MB DNG! */
 /* Write 1-line A53 report to C:\OM3MOD\S2A53.TXT if present (tiny <=124B) */
 mov (s2_a53_rep_len+0x40000000),d0
 cmp 0,d0
 beq 51f
 mov s2_a53_rep_path,a0
 mov s2_dng_mw,a1
 call fopen,[],4
 cmp 0,a0
 beq 51f
 mov a0,a3
 mov s2_a53_rep_buf,a0
 mov 1,d0
 mov (s2_a53_rep_len+0x40000000),d1
 mov a3,a1
 call fwrite,[d2,d3,a2,a3],24
 mov a3,a0
 call fclose,[d2,a2,a3],16
51:
 mov (12,sp),a1
 mov (60,a1),d2                    /* ctrl->status */
 /* Log kind=25 m=12: [12, status, a53_ms, f1_dx, f2_dx, base_noise] */
 mov s2_dng_log+0x40000000,a0
 mov 12,d0;          mov d0,(0,a0)
 mov d2,(4,a0)
 mov (92,a1),d0;     mov d0,(8,a0)  /* a53_ms */
 mov (68,a1),d0;     mov d0,(12,a0) /* dx1 */
 mov (76,a1),d0;     mov d0,(16,a0) /* dx2 */
 mov (96,a1),d0;     mov d0,(20,a0) /* base_noise */
 mov 25,d0
 mov 12,d1
 call it_tap,[d2,d3,a2,a3],24
 cmp S2_V21_OK,d2
 bne .La53_fail
 /* Reload ctrl uncached ptr (a1 was clobbered by it_tap!) and adopt jpg_len, jpg_off, jpg_wh & dng_len */
 mov (12,sp),a1
 mov (64,a1),d0
 mov d0,(s2_a53_jpg_len+0x40000000)
 mov (120,a1),d0
 cmp 0,d0
 bne 515f
 mov S2_STRIP_OFF,d0
515:
 mov d0,(s2_a53_jpg_off+0x40000000)
 mov (124,a1),d0
 mov d0,d1
 and 0xffff,d0
 mov d0,(s2_a53_jpg_w+0x40000000)
 lsr 16,d1
 mov d1,(s2_a53_jpg_h+0x40000000)
 mov (116,a1),d0
 cmp 65536,d0
 bcs 52f
 mov (s2_dng_size+0x40000000),d1
 cmp d1,d0
 bhi 52f
 mov d0,(s2_dng_size+0x40000000)
52:
 mov 1,d0
 ret [d2,d3,a2,a3],96

.La53_fail:
 clr d0
 ret [d2,d3,a2,a3],96

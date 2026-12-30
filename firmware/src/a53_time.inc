/* Physical film, full press to next capture. Only the background worker
 * touches the filesystem. Neither the shutter hook nor a second RAW may
 * overwrite the previous worker's start tick while it updates the JPEG. */
.section .ext13,"ax"
.balign 4
a53_s2_pending: .long 0
a53_s2_tick:    .long 0
a53_s2_state:   .long 0             /* 0 no S2, 1 timed, 2 JPEG safe to check */
a53_s2_start:   .long 0

/* HLS_EVENT after the existing shutter gates, d0 = surviving event.
 * Reset an abandoned press on the next S1. Releasing during an exposure
 * must not discard the start. A blocked press has already become zero. */
a53_press_event:
 cmp 0x02000100,d0
 beq .Ls2_reset
 cmp 0x02000101,d0
 bne .Ls2_return
 mov (a53_armed+0x40000000),d1
 cmp 1,d1
 bne .Ls2_reset
 mov (A53_NO_RV),d1                 /* active roll, no Shift, filters enabled */
 cmp 1,d1
 bne .Ls2_reset
 mov (a53_multi_mode+0x40000000),d1
 cmp 1,d1
 bne .Ls2_reset
 mov (a53_edge+0x40000000),d0
 mov d0,(A53_S2_TICK)
 mov d1,(A53_S2_PENDING)
 ret [],0
.Ls2_reset:
 clr d0
 mov d0,(A53_S2_PENDING)
.Ls2_return:
 ret [],0

/* Called once by the Bayer hook. A timer reading of zero is valid. */
a53_latch_press:
 mov (A53_S2_PENDING),d1
 clr d0
 mov d0,(A53_S2_PENDING)
 mov (A53_S2_TICK),d0
 mov d0,(A53_S2_START)
 mov d1,(A53_S2_STATE)
 ret [],0

a53_request_time:                    /* a0 = uncached control page */
 clr d1
 mov d1,(160,a0)                    /* invalidate stale renderer ACKs */
 mov d1,(164,a0)
 mov (A53_S2_STATE),d1
 cmp 1,d1
 bne 1f
 mov (A53_S2_START),d1
 mov d1,(164,a0)
 mov A53_S2_REQ,d1
 mov d1,(160,a0)
1:
 ret [],0

a53_time_saved:                      /* a0 = control page, a3 = diag */
 mov (A53_S2_STATE),d0
 cmp 1,d0
 bne 1f
 mov (160,a0),d0
 cmp A53_S2_ACK,d0
 bne 1f
 mov (108,a3),d0
 cmp 1024,d0
 bls 1f
 mov (124,a3),d1
 cmp d0,d1
 bne 1f
 mov 2,d0
 mov d0,(A53_S2_STATE)
1:
 ret [],0

/* Runs only after a53_hd_busy cleared and Pool-3 was released. Do not
 * time the end of rendering, the progress bar, or the next user's press.
 * Snapshot shot-local data before publishing armed to the shutter task. */
a53_rearm:
 mov (A53_S2_STATE),d3
 mov (A53_S2_START),d2
 clr d0
 mov d0,(A53_S2_STATE)
 mov d0,(A53_PROG)
 mov 1,d0
 mov d0,(a53_armed+0x40000000)
 clr d0
 mov d0,(a53_job_ready+0x40000000)  /* allow the next S1/S2 only once A53 is armed */
 mov (USCLK),d0
a53_time_elapsed:                    /* d0 end, d2 start, d3 state */
 clr d1
 cmp 0,d3
 bne 1f
 mov -1,d0
 ret [d2,d3,a2,a3],24
1:
 mov d2,(4,sp)
 sub d0,d2
 and 0x7fffffff,d2                  /* 31-bit microsecond down-counter */
 cmp 2,d3
 bne 2f
 mov (4,sp),d3
 call a53_update_time,[d2,d3,a2,a3],20
 mov d0,d1
2:
 mov d2,d0
 ret [d2,d3,a2,a3],24

/* A53 leaves a versioned, shot-specific placeholder in the second
 * sector of APP1. Check the actual file again after closing and DCF
 * registration. No create, truncate, retry or write to the original photo.
 * d2 elapsed us, d3 cookie, a3 diag. d0 returns 1 on write + close. */
a53_update_time:
 mov a53_dcf_path,a0
 mov fb_update_mode,a1              /* r+ as in film_boot_log.inc */
 call fopen,[],4
 cmp 0,a0
 beq .Ls2_fail
 mov a0,a2
 clr d0
 mov 1,d1                           /* SEEK_END */
 call fseek,[d2,d3,a2,a3],20
 cmp 0,d0
 bne .Ls2_close
 mov a2,a0
 call ftell,[d2,a2,a3],16
 mov (108,a3),d1
 cmp d0,d1
 bne .Ls2_close
 mov a2,a0
 mov 512,d0
 mov 2,d1                           /* SEEK_SET */
 call fseek,[d2,d3,a2,a3],20
 cmp 0,d0
 bne .Ls2_close
 mov A53_TXT_UC,a0                 /* worker scratch, reused by the text report */
 mov a2,a1
 mov 1,d0
 mov 72,d1
 call fread,[d2,d3,a2,a3],24
 cmp 72,d0
 bne .Ls2_close
 mov A53_TXT_UC,a0
 mov a53_time_template,a1
1:
 mov (a0),d0
 mov (a1),d1
 cmp d1,d0
 bne .Ls2_close
 inc4 a0
 inc4 a1
 cmp A53_TXT_UC+68,a0
 bne 1b
 mov (a0),d0
 cmp d3,d0
 bne .Ls2_close
 mov a2,a0
 mov 552,d0                         /* only the value and its temporary cookie */
 mov 2,d1
 call fseek,[d2,d3,a2,a3],20
 cmp 0,d0
 bne .Ls2_close
 mov d2,d0
 mov A53_TXT_UC+40,a1
 call a53_format_time,[d2,d3],16
 mov A53_TXT_UC+40,a0
 mov a2,a1
 mov 1,d0
 mov 32,d1
 call fwrite,[d2,d3,a2,a3],24
 cmp 32,d0
 bne .Ls2_close
 mov a2,a0
 call fclose,[d2,a2,a3],16
 cmp 0,d0
 bne .Ls2_fail
 mov 1,d0
 ret [d2,d3,a2,a3],20
.Ls2_close:
 mov a2,a0
 call fclose,[d2,a2,a3],16
.Ls2_fail:
 clr d0
 ret [d2,d3,a2,a3],20

/* d0 microseconds, a1 points to the 24-byte text field followed by the
 * 8-byte cookie. NUL-pad both. The leading 1 of 1xxxxxx becomes a dot. */
a53_format_time:
 clr d2
 .irp off,0,4,8,12,16,20,24,28
 mov d2,(\off,a1)
 .endr
 mov d2,mdr
 mov 1000000,d1
 divu d1,d0
 mov mdr,d3
 call a53_put_u32,[d2,d3],24
 mov a1,d2
 mov d3,d0
 add 1000000,d0
 call a53_put_u32,[d2,d3],24
 mov d2,a0
 mov 46,d0
 movbu d0,(a0)
 mov 32,d0
 movbu d0,(a1)
 mov 115,d0
 movbu d0,(1,a1)
 ret [d2,d3],16

.balign 4
a53_time_template:
 .asciz "ASCII\0\0\0OM3 Film development (S2-ready) n/a"
 .space 20
 .long A53_S2_REQ
 .if (. - a53_time_template) != 68
 .error "S2 timing slot disagrees with write_exif_app1"
 .endif
a53_s_elapsed: .asciz "\nS2_TO_READY_US="
a53_s_na:      .asciz "n/a"
a53_s_exif:    .asciz "\nS2_EXIF_OK="
.balign 64
a53_txt_buf:   .space 768
.section .fb_runtime,"ax"

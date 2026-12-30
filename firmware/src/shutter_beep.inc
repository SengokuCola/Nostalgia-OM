/* The card marker is checked once after mount. Audio runs in its own task.
 * REC_FILE only increments one aligned word. Read/write the shared counters
 * through the uncached alias on both cores. */
.section .hook_sb_done,"ax"
 jmp sb_done_entry
 nop
.section .hook_sb_wav,"ax"
 jmp sb_wav_entry
 nop
 nop
 nop
 nop
 nop
 nop
.section .hook_sb_vol,"ax"
 jmp sb_vol_entry
 nop
 nop
 nop
 nop
.section .ext1,"ax"
sb_done_entry:
 mov (SEC_READY),d0
 and 32,d0
 beq 1f
 jmp sb_record_done
1:
 mov d3,a0
 movhu (a0),d1
 mov 62,d0
 jmp sb_reply_join
.section .fb_runtime,"ax"
sb_wav_entry:
 mov (SEC_READY),d0
 and 32,d0
 beq 1f
 jmp sb_wav_dispatch
1:
 movhu (a3),d1
 mov 2,d0
 call RES_SZ,[d2,d3,a2],16
 jmp sb_wav_stock_resume
sb_vol_entry:
 mov (SEC_READY),d0
 and 32,d0
 beq 1f
 jmp sb_vol_dispatch
1:
 mov 18,d0
 call sget,[],4
 jmp sb_vol_resume
.section .ext13,"ax"
sb_wav_dispatch:
 mov (SB_CUSTOM_ARM),d0
 cmp 1,d0
 bne 1f
 clr d0
 mov d0,(SB_CUSTOM_ARM)            /* 1-shot guard: NEVER loop! */
 mov (SB_WAV_PTR),a0
 cmp 0,a0
 beq 1f
 mov (SB_WAV_LEN),d1
 cmp 44,d1
 bcs 1f
 mov 0xa4000000,a1
 clr d0
 mov d0,(0xa32da430)               /* invalidate stock RES_LOAD cache so AF beep reloads cleanly! */
 mov a1,(76,sp)
 mov d1,(80,sp)
2:
 movbu (a0),d0
 movbu d0,(a1)
 inc a0
 inc a1
 add -1,d1
 bne 2b
 mov (SB_WAV_HITS),d0
 inc d0
 mov d0,(SB_WAV_HITS)
 jmp sb_wav_custom_join
1:
 movhu (a3),d1
 mov 2,d0
 call RES_SZ,[d2,d3,a2],16
 jmp sb_wav_stock_resume
sb_vol_dispatch:
 mov (SB_CUSTOM_ARM),d0
 cmp 1,d0
 bne 1f
 mov (MF_CFG_EVOL),d0
 cmp 6,d0
 bcs 2f
 mov 3,d0
2:
 mov sb_vol_tab,a0
 add d0,a0
 movbu (a0),d0
 jmp sb_vol_resume
1:
 mov 18,d0
 call sget,[],4
 jmp sb_vol_resume
sb_record_done:
 movhu (186,a3),d0
 cmp 4097,d0                      /* a still capture job */
 bne 1f
 mov 4,d0
 mov d0,(FS_BLACKOUT)             /* Test 28: clear IMG2 across still capture blackout */
 movbu (268,a3),d0                /* only arm wind-lock when the recorder wrote a real still photo */
 cmp 0,d0
 bne 1f
 call wl_on_shot,[],0
 .ifdef OM3_IS_TIMING
 mov d2,d0
 exthu d0
 cmp 0,d0
 bne 1f
 movbu (268,a3),d0
 cmp 0,d0
 bne 1f
 mov (20,a3),d1                    /* opaque recorder-owned EXIF parameter pointer */
 mov 10,d0
 mov 0,a0
 call it_tap,[d2,d3,a2,a3],24
 .endif
1:
 mov (MF_CFG_ESND),d0
 cmp 0,d0
 bne 2f
 mov (sb_enabled+0x40000000),d0
 cmp 1,d0
 bne sb_resume
2:
 mov d2,d0
 exthu d0
 cmp 0,d0
 bne sb_resume
 movhu (186,a3),d0
 cmp 4097,d0                      /* a still capture job */
 bne sb_resume
 movbu (268,a3),d0                /* the recorder skipped its actual file-write path */
 cmp 0,d0
 bne sb_resume
 mov (20,a3),a0                   /* pExifParam still belongs to this packet */
 cmp 0,a0
 beq sb_resume
 mov (SB_JOBS),d0
 inc d0
 mov d0,(SB_JOBS)
 movhu (6110,a0),d0               /* CameraSettings.DriveMode[4], per exposure */
 mov d0,(SB_DRIVE)
sb_resume:
 mov d3,a0
 movhu (a0),d1
 mov 62,d0
 jmp sb_reply_join

/* sb_on_s2: called from hook_shutter on S2 full-press (0x02000101) for 0ms shutter sound. */
sb_on_s2:
 mov (MF_CFG_ESND),d0
 cmp 0,d0
 bne 1f
 mov (sb_enabled+0x40000000),d0
 cmp 1,d0
 bne 9f
1:
 movbu (UI_PSW),d0
 cmp 2,d0
 bne 9f
 movhu (LG_GUI),d0
 cmp 0x0801,d0
 bne 9f
 call sdk_darkroom_busy,[],0
 cmp 0,d0
 bne 9f
 mov (MF_CFG_WIND),d0
 cmp 0,d0
 beq 2f
 mov (WL_NEED),d0
 cmp 0,d0
 bne 9f
2:
 mov 1222,d0                       /* Silent Mode (1 = electronic shutter ON) */
 call sget,[],4
 cmp 1,d0
 bne 9f
 mov 3265,d0                       /* Drive Mode (0 = Single) */
 call sget,[],4
 cmp 0,d0
 bne 9f
 mov (sb_produced+0x40000000),d0
 inc d0
 mov d0,(sb_produced+0x40000000)
9:
 ret [d2,d3,a2,a3],20

sb_arm:
 mov (sb_checked),d0
 cmp 0,d0
 bne sb_arm_out
 call hl_ok,[a2],16
 cmp 0,d0
 bne sb_arm_out
 mov 1,d0
 mov d0,(sb_checked)
 .ifdef OM3_HIGHLIGHT_TRIAL
 mov 1,d0
 mov d0,(hilat_checked+0x40000000)
 mov hilat_path,a0
 mov lg_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq 91f
 call fclose,[d2,a2,a3],16
 mov 1,d0
 mov d0,(hilat_enabled+0x40000000)
91:
 .endif
 mov sb_path,a0
 mov lg_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq 92f
 call fclose,[d2,a2,a3],16
 mov 1,d0
 mov d0,(sb_enabled+0x40000000)
92:
 mov 56,d0
 mov d0,(4,sp)
 mov 8192,d0
 mov d0,(8,sp)
 mov sb_stack,a0
 mov a0,(12,sp)
 mov sb_name,a0
 mov sb_worker,a1
 clr d0
 mov d0,d1
 call sdl_task_create,[d2,d3,a2,a3],56
 cmp 0,d0
 blt sb_arm_out
 exth d0
 call sdl_task_start,[d2,d3,a2],16
sb_arm_out:
 ret [d2,d3,a2,a3],32
sb_worker:
 add -20,sp
 clr d3
 mov 0,a3
sb_wait:
 mov 5,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 /* Preload active SHUTTER{1..3}.WAV into RAM while idle so Shot #1 never waits on darkroom SD lock! */
 mov (MF_CFG_ESND),d0
 cmp 1,d0
 bcs sb_check_prod
 cmp 4,d0
 bcc sb_check_prod
 mov (SB_WAV_SLOT),d1
 cmp d0,d1
 beq sb_check_prod
 call sdk_darkroom_busy,[],0
 cmp 0,d0
 bne sb_check_prod
 call sb_load_wav,[d2,d3,a2,a3],48
sb_check_prod:
 mov (sb_produced+0x40000000),d0
 cmp d3,d0
 beq sb_check_mf_beep
 call sb_play,[d2,d3,a2,a3],20
 mov d0,(SB_RESULT)
 cmp 0,d0
 beq sb_consumed
 mov (SB_REFUSED),d0
 inc d0
 mov d0,(SB_REFUSED)
sb_consumed:
 inc d3
 mov d3,(SB_CONSUMED)
sb_check_mf_beep:
 mov (MF_BEEP_REQ),d0
 cmp a3,d0
 beq sb_wait
 mov d0,a3
 call mf_play_beep,[d2,d3,a2,a3],20
 bra sb_wait
mf_play_beep:
 /* Route 3 = camera Beep channel; returns 0 when Beep OFF or Silent Mode ON. */
 mov 3,d0
 call sb_sound_route,[d2,d3,a2],36
 cmp 0,d0
 beq mf_beep_out
 mov 2,d2
 cmp 2,d0
 beq 1f
 mov 3,d2
 cmp 16,d0
 beq 1f
 mov 1,d2
1:
 mov d2,d1
 mov 4,d0
 call sb_shutter_sound,[d2,d3,a2,a3],60
 mov 80,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 mov d2,d1
 mov 4,d0
 call sb_shutter_sound,[d2,d3,a2,a3],60
mf_beep_out:
 ret [d2,d3,a2,a3],20
/* sb_load_wav: `call sb_load_wav,[d2,d3,a2,a3],48`:
 * Load C:\OM3MOD\SHUTTER{1..3}.WAV (WITH full 44-byte RIFF/WAVE header intact!)
 * into an uncached Pool-3 buffer allocated once via s2_pool_alloc, using a
 * stack-built path so .ext13 is NEVER mutated and stays safely under 580 KB.
 * Returns d0 = 1 if valid WAV is ready at SB_WAV_PTR, 0 otherwise. */
.set SB_WAV_MAX,  180224            /* 176 KiB (~0.93 s @ 48 kHz 16-bit stereo) */
sb_load_wav:
 add -1072,sp
 mov (MF_CFG_ESND),d2
 cmp 1,d2
 bcs .Lsbw_none
 cmp 4,d2
 bcc .Lsbw_none
 mov (SB_WAV_BUF),d0
 cmp 0,d0
 beq .Lsbw_alloc
 mov (SB_WAV_SLOT),d0
 cmp d2,d0
 bne .Lsbw_reload
 mov (SB_WAV_LEN),d0
 cmp 44,d0
 bcs .Lsbw_fail
 mov 1,d0
 bra .Lsbw_ret
.Lsbw_alloc:
 mov 1,d0
 mov d0,(4,sp)
 mov d0,(8,sp)
 mov SB_WAV_MAX,d0
 mov 2,d1
 mov sb_pool_name,a0
 mov 3,a1
 call s2_pool_alloc,[d2,d3,a2,a3],52
 cmp 0,d0
 beq .Lsbw_fail
 cmp 0x80000000,d0
 bcc 1f
 add 0x40000000,d0                  /* cached 0x6xxxxxxx -> uncached 0xaxxxxxxx */
1:
 mov d0,(SB_WAV_BUF)
 bra .Lsbw_reload
.Lsbw_none:
 clr d0
 mov d0,(SB_WAV_SLOT)
 mov d0,(SB_WAV_LEN)
 bra .Lsbw_ret
.Lsbw_reload:
 mov d2,(SB_WAV_SLOT)
 clr d0
 mov d0,(SB_WAV_LEN)
 /* Copy "C:\OM3MOD\SHUTTER1.WAV" onto stack at (1040,sp) and patch digit '1'..'3' safely! */
 mov sb_wav_path,a0
 mov sp,a1
 add 1040,a1
 mov 24,d1
1:
 movbu (a0),d0
 movbu d0,(a1)
 inc a0
 inc a1
 add -1,d1
 bne 1b
 mov sp,a0
 add 1040,a0
 mov d2,d0
 add '0',d0
 movbu d0,(17,a0)                  /* stack_path[17] = '1'..'3' */
 mov lg_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq .Lsbw_fail
 mov a0,(16,sp)                    /* fp */
 /* Read 12-byte RIFF/WAVE header into (32,sp) and keep FULL RIFF WAV intact! */
 mov sp,a0
 add 32,a0
 mov (16,sp),a1
 mov 1,d0
 mov 12,d1
 call fread,[d2,d3,a2,a3],24
 cmp 12,d0
 bne .Lsbw_close
 mov (32,sp),d0
 cmp 0x46464952,d0                 /* "RIFF" */
 bne .Lsbw_close
 mov (40,sp),d0
 cmp 0x45564157,d0                 /* "WAVE" */
 bne .Lsbw_close
 mov (36,sp),d3
 add 8,d3                          /* total_size = riff_size + 8 */
 cmp 44,d3
 bcs .Lsbw_close
 mov SB_WAV_MAX,d0
 cmp d0,d3
 bhi .Lsbw_close
 mov d3,(20,sp)                    /* total_size */
 mov (SB_WAV_BUF),a3
 mov (32,sp),d0
 mov d0,(0,a3)
 mov (36,sp),d0
 mov d0,(4,a3)
 mov (40,sp),d0
 mov d0,(8,a3)
 add 12,a3
 mov (20,sp),d3
 add -12,d3
.Lsbw_loop:
 cmp 0,d3
 beq .Lsbw_done
 mov 1024,d2
 cmp d2,d3
 bcc 1f
 mov d3,d2
1:
 mov sp,a0
 add 32,a0
 mov (16,sp),a1
 mov 1,d0
 mov d2,d1
 call fread,[d2,d3,a2,a3],24
 cmp d2,d0
 bne .Lsbw_close
 mov sp,a2
 add 32,a2
 mov d2,d1
2:
 movbu (a2),d0
 movbu d0,(a3)
 inc a2
 inc a3
 add -1,d1
 bne 2b
 sub d2,d3
 bra .Lsbw_loop
.Lsbw_done:
 mov (16,sp),a0
 call fclose,[d2,a2,a3],16
 mov (SB_WAV_BUF),d0
 mov d0,(SB_WAV_PTR)
 mov (20,sp),d0
 mov d0,(SB_WAV_LEN)
 mov 1,d0
 bra .Lsbw_ret
.Lsbw_close:
 mov (16,sp),a0
 call fclose,[d2,a2,a3],16
.Lsbw_fail:
 clr d0
.Lsbw_ret:
 add 1072,sp
 ret [d2,d3,a2,a3],48

sb_play:
 /* Match the route selected by the stock single-shutter caller at 60cf1374.
  * When custom e-shutter sound (MF_CFG_ESND 1..3) has a valid WAV on card,
  * play it via sb_play_raw with our 6-step volume (MF_CFG_EVOL 0..5);
  * otherwise fall back to the stock built-in shutter sound pair. */
 mov 1,d0
 call sb_sound_route,[d2,d3,a2],36
 mov 2,d2
 cmp 2,d0
 beq sb_route_ok
 mov 3,d2
 cmp 16,d0
 beq sb_route_ok
 mov 1,d2
sb_route_ok:
 mov (MF_CFG_ESND),d0
 cmp 1,d0
 bcs sb_start
 cmp 4,d0
 bcc sb_start
 call sb_load_wav,[d2,d3,a2,a3],48
 cmp 0,d0
 beq sb_start
 /* Arm 1-shot custom WAV intercept and let stock sb_shutter_sound(0, route)
  * handle 100% of audio session locking, speaker amp unmute, volume & completion! */
 mov 1,d0
 mov d0,(SB_CUSTOM_ARM)
 mov d2,d1
 clr d0
 call sb_shutter_sound,[d2,d3,a2,a3],60
 cmp 0,d0
 beq sb_play_out
 clr d1
 mov d1,(SB_CUSTOM_ARM)
 bra sb_play_out
sb_start:
 mov d2,d1
 clr d0
 call sb_shutter_sound,[d2,d3,a2,a3],60
 cmp 0,d0
 bne sb_play_out
 mov d2,d1
 mov 1,d0
 call sb_shutter_sound,[d2,d3,a2,a3],60
sb_play_out:
 ret [d2,d3,a2,a3],20
sb_vol_tab: .byte 50, 60, 72, 84, 92, 100
sb_path: .asciz "C:\\OM3MOD\\BEEP.TXT"
sb_wav_path: .asciz "C:\\OM3MOD\\SHUTTER1.WAV"
sb_pool_name: .asciz "SB_WAV"
sb_name: .asciz "CAD_BEEP"
.balign 4
sb_checked: .long 0
sb_enabled: .long 0
sb_produced: .long 0
sb_wav_state: .space 24, 0         /* +0 buf, +4 ptr, +8 len, +12 loaded_slot, +16 hook_hits, +20 custom_arm */
.set SB_WAV_BUF,  sb_wav_state + 0x40000000
.set SB_WAV_PTR,  sb_wav_state + 4 + 0x40000000
.set SB_WAV_LEN,  sb_wav_state + 8 + 0x40000000
.set SB_WAV_SLOT, sb_wav_state + 12 + 0x40000000
.set SB_WAV_HITS, sb_wav_state + 16 + 0x40000000
.set SB_CUSTOM_ARM, sb_wav_state + 20 + 0x40000000
mf_beep_req: .long 0
.set MF_BEEP_REQ,mf_beep_req+0x40000000
sb_diag: .space 20
.set SB_JOBS,sb_diag+0x40000000
.set SB_DRIVE,SB_JOBS+4
.set SB_RESULT,SB_JOBS+8
.set SB_REFUSED,SB_JOBS+12
.set SB_CONSUMED,SB_JOBS+16
.balign 16
sb_stack: .space 8192
 .include "hilat_trial.inc"

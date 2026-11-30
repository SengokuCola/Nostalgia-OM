/* A2 background card worker. The post-close producer publishes three fixed
 * 64-byte records. Only this worker consumes them. All writes use a private
 * same-directory temporary path (never open the final path for writing).
 * A native rename publishes the closed, length-checked, byte-compared copy.
 */
.section .fb_runtime,"ax"
.set IRS_BLOCK,8192                /* two blocks fit the 16 KiB native pool */
.balign 4
irs_tries: .long 0,0,0
ir_copy_poll:
 mov (SEC_READY),d0
 btst 32,d0
 beq irs_idle
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 bne irs_idle
 mov (ir_range_mode+0x40000000),d0
 cmp 0,d0
 bne irs_idle
 mov 61440,d1
 mov (MS_A),d0
 cmp d1,d0
 beq 1f
 mov (MS_B),d0
 cmp d1,d0
 beq 1f
 mov (MS_C),d0
 cmp d1,d0
 bne irs_idle
1:
 mov ir_closed_slots+0x40000000,a3
 mov irs_tries+0x40000000,a2
 mov 3,d2
2:
 mov (a3),d0
 cmp 1,d0
 beq 3f
 add 64,a3
 inc4 a2
 add -1,d2
 bne 2b
irs_idle:
 ret [d2,d3,a2,a3],24
3:
 mov 2,d0
 mov d0,(a3)
 mov a3,a0
 call irs_copy,[d2,d3,a2,a3],24
 cmp 1,d0
 bne 4f
 mov (a2),d1                    /* transient source/heap/open failure */
 inc d1
 mov d1,(a2)
 cmp 3,d1
 bcs 4f
 mov 6,d0
4:
 mov d0,(a3)
 ret [d2,d3,a2,a3],24

/* a0 handle -> d0 length, seek back to start; negative on failure. */
irs_size:
 mov a0,a2
 clr d0
 mov 1,d1
 call OS_FSEEK,[d2,d3,a2,a3],20
 cmp 0,d0
 bne 1f
 mov a2,a0
 call OS_FTELL,[d2,a2,a3],16
 mov d0,d2
 mov a2,a0
 clr d0
 mov 2,d1
 call OS_FSEEK,[d2,d3,a2,a3],20
 cmp 0,d0
 bne 1f
 mov d2,d0
 ret [d2,a2],12
1:
 mov -1,d0
 ret [d2,a2],12

/* Compare first IFD's scalar ImageWidth and ImageLength, in any order.
 * ORI camera files in A1 have IIRO, first IFD at 8, and 5220x3912 pixels.
 * Called with the complete first block (8 KiB). */
irs_header:
 mov (a0),d0
 cmp 0x4f524949,d0
 bne 5f
 mov (4,a0),d0
 cmp 8,d0
 bne 5f
 movhu (8,a0),d2
 cmp 2,d2
 bcs 5f
 cmp 128,d2
 bhi 5f
 add 10,a0
 clr d3
1:
 movhu (a0),d0
 cmp 256,d0
 beq 2f
 cmp 257,d0
 bne 4f
 mov 3912,d1
 mov 2,a1
 bra 3f
2:
 mov 5220,d1
 mov 1,a1
3:
 movhu (2,a0),d0
 cmp 4,d0
 bne 5f
 movhu (4,a0),d0
 cmp 1,d0
 bne 5f
 movhu (6,a0),d0
 cmp 0,d0
 bne 5f
 movhu (8,a0),d0
 cmp d1,d0
 bne 5f
 movhu (10,a0),d0
 cmp 0,d0
 bne 5f
 mov a1,d0
 or d0,d3
4:
 add 12,a0
 add -1,d2
 bne 1b
 cmp 3,d3
 bne 5f
 mov 1,d0
 ret [d2,d3],12
5:
 clr d0
 ret [d2,d3],12

/* a0/a1 buffers, d0 byte count; return 1 if equal. */
irs_equal:
 mov d0,d1
 lsr 2,d1
 beq 2f
1:
 mov (a0),d2
 mov (a1),d3
 cmp d2,d3
 bne 5f
 inc4 a0
 inc4 a1
 add -1,d1
 bne 1b
2:
 and 3,d0
 beq 4f
3:
 movbu (a0),d2
 movbu (a1),d3
 cmp d2,d3
 bne 5f
 inc a0
 inc a1
 add -1,d0
 bne 3b
4:
 mov 1,d0
 ret [d2,d3],12
5:
 clr d0
 ret [d2,d3],12

/* a0 = queued slot. Stack: 4 source, 8 temp, 12 result, 16 remain,
 * 20 mode (0 copy / 1 verify private temp / 2 verify published path),
 * 24..47 private temporary filename.
 * a3=record, a2=two aligned streaming buffers, d2=current block size.
 */
irs_copy:
 add -48,sp
 mov a0,a3
 mov 0,a2
 clr d0
 mov d0,(4,sp)
 mov d0,(8,sp)
 mov d0,(20,sp)
 mov 1,d0
 mov d0,(12,sp)
 mov (4,a3),d0
 cmp 1048576,d0
 bcs irs_invalid
 cmp 67108864,d0
 bhi irs_invalid
 mov a3,a0
 add 40,a0
 mov sp,a1
 add 24,a1
 mov 19,d1                        /* C:\OM3MOD\abcdefgh. */
1:
 movbu (a0),d0
 movbu d0,(a1)
 inc a0
 inc a1
 add -1,d1
 bne 1b
 mov 65,d0
 movbu d0,(a1)                    /* .A2T */
 mov 50,d0
 movbu d0,(1,a1)
 mov 84,d0
 movbu d0,(2,a1)
 clr d0
 movbu d0,(3,a1)
 mov a3,a0
 add 40,a0
 mov lg_mr,a1
 call OS_FOPEN,[],4
 cmp 0,a0
 bne irs_collision_close
 mov sp,a0
 add 24,a0
 mov lg_mr,a1
 call OS_FOPEN,[],4
 cmp 0,a0
 bne irs_orphan
 mov a3,a0
 add 8,a0
 mov lg_mr,a1
 call OS_FOPEN,[],4
 cmp 0,a0
 beq irs_finish
 mov a0,(4,sp)
 call irs_size,[d2,a2],12
 mov (4,a3),d1
 cmp d1,d0
 bne irs_invalid
 mov 2*IRS_BLOCK,d0
 call malloc,[],4
 mov a0,a2
 cmp 0,a2
 beq irs_finish
 mov (4,a3),d0
 mov d0,(16,sp)
 clr d3
irs_block:
 mov (16,sp),d2
 cmp IRS_BLOCK,d2
 bls 2f
 mov IRS_BLOCK,d2
2:
 mov a2,a0
 mov (4,sp),a1
 mov 1,d0
 mov d2,d1
 call OS_FREAD,[d2,d3,a2,a3],24
 cmp d2,d0
 bne irs_failed
 mov (20,sp),d0
 cmp 0,d0
 bne irs_verify
 mov (8,sp),a1
 cmp 0,a1
 bne irs_write
 mov a2,a0
 call irs_header,[d2,d3],12
 cmp 0,d0
 beq irs_invalid
 mov sp,a0
 add 24,a0
 mov lg_mw,a1
 call OS_FOPEN,[],4
 cmp 0,a0
 beq irs_finish
 mov a0,(8,sp)
 mov a0,a1
irs_write:
 mov a2,a0
 mov 1,d0
 mov d2,d1
 call fwrite,[d2,d3,a2,a3],24
 cmp d2,d0
 bne irs_failed
 bra irs_block_done
irs_verify:
 mov a2,a0
 add IRS_BLOCK,a0
 mov (8,sp),a1
 mov 1,d0
 mov d2,d1
 call OS_FREAD,[d2,d3,a2,a3],24
 cmp d2,d0
 bne irs_failed
 mov a2,a0
 mov a2,a1
 add IRS_BLOCK,a1
 mov d2,d0
 call irs_equal,[d2,d3],12
 cmp 0,d0
 beq irs_failed
irs_block_done:
 mov (16,sp),d0
 sub d2,d0
 mov d0,(16,sp)
 beq irs_end_pass
 inc d3
 cmp 64,d3
 bne 6f
 clr d3
 mov 1,d0
 call sdl_dly_tsk,[d2,a2,a3],16    /* yield to stock acquisition and media */
6:
 jmp irs_block
irs_end_pass:
 mov (8,sp),a0
 clr d0
 mov d0,(8,sp)
 call OS_FCLOSE,[d2,a2,a3],16
 cmp 0,d0
 bne irs_failed
 mov (20,sp),d0
 cmp 2,d0
 beq irs_confirmed
 cmp 0,d0
 bne irs_publish
 mov 1,d0
 mov d0,(20,sp)
 mov sp,a0
 add 24,a0
irs_open_verify:
 mov lg_mr,a1
 call OS_FOPEN,[],4
 cmp 0,a0
 beq irs_failed
 mov a0,(8,sp)
 call irs_size,[d2,a2],12
 mov (4,a3),d1
 cmp d1,d0
 bne irs_failed
 mov d1,(16,sp)
 mov (4,sp),a0
 call irs_size,[d2,a2],12
 mov (4,a3),d1
 cmp d1,d0
 bne irs_failed
 jmp irs_block
irs_publish:
 mov a3,a0
 add 40,a0
 mov lg_mr,a1
 call OS_FOPEN,[],4
 cmp 0,a0
 bne irs_collision_close
 mov sp,a0
 add 24,a0
 mov a3,a1
 add 40,a1
 call irs_rename,[d2,d3,a2,a3],36
 cmp 0,d0
 bne irs_rename_failed
 mov 2,d0
 mov d0,(20,sp)
 mov a3,a0
 add 40,a0
 jmp irs_open_verify
irs_confirmed:
 mov 3,d0
 bra irs_status
irs_collision_close:
 call OS_FCLOSE,[d2,a2,a3],16
 mov 4,d0
 bra irs_status
irs_orphan:
 call OS_FCLOSE,[d2,a2,a3],16
irs_failed:
 mov (20,sp),d0
 cmp 2,d0
 beq irs_rename_failed
 mov 6,d0
 bra irs_status
irs_invalid:
 mov 5,d0
 bra irs_status
irs_rename_failed:
 mov 7,d0
irs_status:
 mov d0,(12,sp)
irs_finish:
 mov (8,sp),a0
 cmp 0,a0
 beq 1f
 call OS_FCLOSE,[d2,a2,a3],16
1:
 mov (4,sp),a0
 cmp 0,a0
 beq 2f
 call OS_FCLOSE,[d2,a2,a3],16
2:
 cmp 0,a2
 beq 3f
 mov a2,a0
 call free,[],4
3:
 mov (12,sp),d0
 add 48,sp
 ret [d2,d3,a2,a3],24

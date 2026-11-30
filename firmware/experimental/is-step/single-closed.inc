/* Observe a successful native tripod-file close. Only queue a copy of the
 * single-frame ORI. Never open a file or hold a recorder pointer on return.
 * rec_media_close uses media+78 for type and media+36 for DCF file info.
 * The native 0x608b52ec formatter reads directory->name at +8 and the file
 * stem at +12. The current close's actual type determines the extension.
 * ORI=8 in the stock 0x606e5fe0 extension table; media drive 0 is C.
 */
.section .hook_ir_closed,"ax"
 jmp ir_closed_gate

.section .ext13,"ax"
.balign 4
ir_closed_window: .long 0
/* Uncached boot-local state, published last. Each 64-byte record is
 * {state,size,src[32],dst[24]}. The worker never returns state to empty. */
ir_closed_slots: .space 192

.section .fb_runtime,"ax"
ir_closed_gate:
 mov d0,d2                          /* original close result, incl. error */
 cmp 0,d2
 bne ir_closed_replay
 mov (SEC_READY),d0
 btst 32,d0
 beq ir_closed_replay
 mov (20,sp),a0                     /* native callee's original media object */
 add -12,sp
 mov d1,(4,sp)
 mov a1,(8,sp)
 call ir_closed_publish,[d2,d3,a2,a3],20
 mov (8,sp),a1
 mov (4,sp),d1
 add 12,sp
ir_closed_replay:
 mov d2,d0
 mov (16,sp),a0
 movhu d2,(a0)
 jmp ir_closed_resume

ir_closed_publish:
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 bne .Lsc_early
 .ifdef OM3_IS_RANGE_OPTION
 mov (ir_range_mode+0x40000000),d0
 cmp 0,d0
 bne .Lsc_early
 .endif
 mov (ir_phase+0x40000000),d0
 cmp 0,d0
 bne .Lsc_early
 mov (ir_closed_window+0x40000000),d2
 cmp 1,d2
 bcs .Lsc_early
 cmp 3,d2
 bhi .Lsc_early
 mov (ir_round+0x40000000),d0
 cmp d2,d0
 bne .Lsc_early
 cmp 0,a0
 beq .Lsc_early
 movhu (78,a0),d0
 cmp 8,d0
 bne .Lsc_early
 cmp 8,d3
 bcs .Lsc_early
 cmp 0x4000000,d3
 bhi .Lsc_early
 /* rec_file_record_pixshift_sr_single passes this very length to write. */
 mov (64,a0),d0
 cmp d3,d0
 bne .Lsc_early
 mov (36,a0),a1
 cmp 0,a1
 beq .Lsc_early
 movhu (36,a1),d0
 cmp 0,d0                          /* real native drive + 'C' */
 bne .Lsc_early
 bra .Lsc_lookup
.Lsc_early:
 ret [d2,d3,a2,a3],20
.Lsc_lookup:
 mov (8,a1),a0
 cmp 0,a0
 beq .Lsc_early
 movhu (22,a0),d0
 cmp 100,d0
 bcs .Lsc_early
 cmp 999,d0
 bhi .Lsc_early
 movhu (38,a1),d0
 cmp 1,d0
 bcs .Lsc_early
 cmp 9999,d0
 bhi .Lsc_early
 add 8,a0                           /* 8-byte actual DCF folder */
 add 12,a1                          /* 8-byte actual DCF basename */
 mov ir_closed_slots+0x40000000,a2
 add -1,d2
 cmp 0,d2
 beq .Lsc_free
.Lsc_prior:
 mov (a2),d0
 cmp 0,d0                           /* missing prior close: cannot label */
 beq .Lsc_early
 .irp byte,0,1,2,3,4,5,6,7
 movbu (\byte,a1),d0
 movbu (50+\byte,a2),d1             /* dst+10, previous file stem */
 cmp d0,d1
 bne .Lsc_next
 .endr
 bra .Lsc_early                     /* duplicate or same name in another dir */
.Lsc_next:
 add 64,a2
 add -1,d2
 bne .Lsc_prior
.Lsc_free:
 mov (a2),d0
 cmp 0,d0
 bne .Lsc_early
 mov d3,(4,a2)
 mov a2,a3
 add 16,a3                          /* src+8: validated directory */
 clr d2
.Lsc_char:
 cmp 8,d2
 bne .Lsc_read
 mov a1,a0
 mov 92,d0
 movbu d0,(a3)                      /* src separator */
 inc a3
.Lsc_read:
 movbu (a0),d0
 cmp 48,d0
 bcs .Lsc_invalid
 cmp 57,d0
 bls .Lsc_copy
 cmp 3,d2
 bcs .Lsc_invalid                   /* folder's first 3, stem's last 4 digits */
 cmp 12,d2
 bcc .Lsc_invalid
 cmp 65,d0
 bcs .Lsc_invalid
 cmp 90,d0
 bls .Lsc_copy
 cmp 95,d0
 beq .Lsc_copy
 cmp 97,d0
 bcs .Lsc_invalid
 cmp 122,d0
 bhi .Lsc_invalid
.Lsc_copy:
 movbu d0,(a3)
 inc a3
 inc a0
 inc d2
 cmp 16,d2
 bne .Lsc_char
 /* All strings fit their fixed fields incl. explicitly written NUL.
  * Avoid unaligned word loads/stores from the packed 8.3 fields. */
 mov ir_closed_prefix,a1
 mov a2,a0
 add 8,a0
 mov 8,d1
 calls ir_closed_copy
 mov ir_closed_ori,a1
 mov a3,a0
 mov 5,d1
 calls ir_closed_copy
 mov ir_closed_dest,a1
 mov a2,a0
 add 40,a0
 mov 10,d1
 calls ir_closed_copy
 mov a2,a1
 add 25,a1
 mov 8,d1
 calls ir_closed_copy
 mov ir_closed_orf,a1
 mov 5,d1
 calls ir_closed_copy
 clr d0
 mov d0,(ir_closed_window+0x40000000)
 mov 1,d0
 mov d0,(a2)                        /* publish only after both paths are ready */
.Lsc_invalid:
 ret [d2,d3,a2,a3],20
ir_closed_copy:
 movbu (a1),d0
 movbu d0,(a0)
 inc a1
 inc a0
 add -1,d1
 bne ir_closed_copy
 rets
ir_closed_prefix: .ascii "C:\\DCIM\\"
ir_closed_dest: .ascii "C:\\OM3MOD\\"
ir_closed_ori: .asciz ".ORI"
ir_closed_orf: .asciz ".ORF"

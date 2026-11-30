/* IS-C1 observes stock-initiated BodyIS requests. Never writes to a
 * controller descriptor, starts a request or replaces a completion. */
.section .hook_ic_submit,"ax"
 jmp ic_submit_gate
.section .hook_ic_reply,"ax"
 jmp ic_reply_gate

.section .fb_runtime,"ax"
ic_submit_gate:
 mov (SEC_READY),d2                 /* original continuation assigns d2 */
 btst 32,d2
 beq ic_submit_replay
 jmp ic_submit_select
ic_submit_replay:
 mov a0,a3
 mov 12,a2
 add a3,a2
 jmp ic_submit_back
ic_reply_gate:
 mov (SEC_READY),d1
 btst 32,d1
 beq ic_reply_replay
 jmp ic_reply_select
ic_reply_replay:
 mov (a3),d1
 cmp 0,d1
 beq 1f
 jmp ic_reply_call
1:
 jmp ic_reply_exit

.section .ext13,"ax"
 .ifdef OM3_IS_ACTIVE_STEP
 .ifdef OM3_IS_RETAIN_STAGE
 .ifdef OM3_IS_POSE_TRACE
 .ifdef OM3_IS_TRAVEL_TEST
 .ifdef OM3_IS_TRAVEL_DIAGNOSTICS
 .ifdef OM3_IS_TRAVEL_STAGED
 .ifdef OM3_IS_CENTER_SHIFT
ic_header: .asciz "IS-S2 factory center-register shift, capacity 320. Normal single-shot SET0 up to -4000.\r\n"
is_series_arm_file: .asciz "C:\\OM3MOD\\S2TEST.TXT"
a5_right_file: .asciz "C:\\OM3MOD\\S2RIGHT.TXT"
 .else
 .ifdef OM3_IS_SINGLE_SHOT
ic_header: .asciz "IS-S1 normal single-shot X/Y sweep, capacity 320. Standalone S-IS Off staged moves.\r\n"
is_series_arm_file: .asciz "C:\\OM3MOD\\S1TEST.TXT"
a5_right_file: .asciz "C:\\OM3MOD\\S1RIGHT.TXT"
 .else
ic_header: .asciz "IS-A8 staged travel, capacity 224. Tagged absolute moves and between-move dwell.\r\n"
is_series_arm_file: .asciz "C:\\OM3MOD\\A8TEST.TXT"
a5_right_file: .asciz "C:\\OM3MOD\\A8RIGHT.TXT"
 .endif
 .endif
 .else
 .ifdef OM3_IS_TRAVEL_ACK_TRACE
ic_header: .asciz "IS-A7 acknowledgement diagnostics, capacity 224. Drive errors read after reply.\r\n"
is_series_arm_file: .asciz "C:\\OM3MOD\\A7TEST.TXT"
a5_right_file: .asciz "C:\\OM3MOD\\A7RIGHT.TXT"
 .else
ic_header: .asciz "IS-A6 travel diagnostics, capacity 224. First-slot START and CURRENT; native GET2.\r\n"
is_series_arm_file: .asciz "C:\\OM3MOD\\A6TEST.TXT"
a5_right_file: .asciz "C:\\OM3MOD\\A6RIGHT.TXT"
 .endif
 .endif
 .else
ic_header: .asciz "IS-A5 travel test, capacity 224. Tagged setup, first slot, home, and faults.\r\n"
is_series_arm_file: .asciz "C:\\OM3MOD\\A5TEST.TXT"
a5_right_file: .asciz "C:\\OM3MOD\\A5RIGHT.TXT"
 .endif
 .else
 .ifdef OM3_IS_MOSAIC_TEST
ic_header: .asciz "IS-A4 mosaic repeat, capacity 144. Setup tags A400..A405; stock dither retained.\r\n"
is_series_arm_file: .asciz "C:\\OM3MOD\\A4TEST.TXT"
 .else
ic_header: .asciz "IS-A3 horizontal endpoints, capacity 144. Setup tags A300..A303.\r\n"
 .endif
 .endif
 .else
ic_header: .asciz "IS-A2 fixed-pose series, capacity 144. Setup tags A200/A201/A202.\r\n"
 .endif
 .else
 .ifdef OM3_IS_ACTIVE_RANGE
ic_header: .asciz "IS-R1 positive X sweep, capacity 72. Tripod targets 0,0,5,10,15,20,0,0.\r\n"
 .else
ic_header: .asciz "IS-A1 tripod targets 1/2/3: (0,0) (+5,0) (0,0), capacity 72. Kind 11 submit; kind 12 transport completion.\r\n"
 .endif
 .endif
 .else
ic_header: .asciz "IS-C1 native drive trace, capacity 72. Kind 11 submit; kind 12 transport completion.\r\n"
 .endif

/* In both observation points the displaced code overwrites the scratch
 * register. Filter before allocating a stack frame on unrelated traffic. */
.macro IC_SELECT desc,tmp,replay
 mov (it_armed+0x40000000),\tmp
 cmp 1,\tmp
 bne 8f
 movhu (12,\desc),\tmp
 extbu \tmp
 .ifdef OM3_IS_POSE_TRACE
 .ifdef OM3_IS_SINGLE_SHOT
 cmp 8,\tmp
 beq 9f
 cmp 9,\tmp
 beq 9f
 cmp 10,\tmp
 beq 9f
 cmp 12,\tmp
 beq 9f
 .ifdef OM3_IS_CENTER_SHIFT
 cmp 41,\tmp
 beq 9f
 .endif
 .else
 cmp 9,\tmp
 beq 9f
 cmp 12,\tmp
 beq 9f
 .endif
 .else
 cmp 8,\tmp
 bcs 8f
 cmp 12,\tmp
 bls 9f
 cmp 16,\tmp
 beq 9f
 .endif
8:
 jmp \replay
9:
.endm
.macro IC_SAVE
 add -24,sp
 mov d0,(4,sp)
 mov d1,(8,sp)
 mov a0,(12,sp)
 mov a1,(16,sp)
 mov mdr,d0
 mov d0,(20,sp)
.endm
.macro IC_RETURN replay
 mov (20,sp),d0
 mov d0,mdr
 mov (16,sp),a1
 mov (12,sp),a0
 mov (8,sp),d1
 mov (4,sp),d0
 add 24,sp
 jmp \replay
.endm
ic_submit_select:
 IC_SELECT a0,d2,ic_submit_replay
 IC_SAVE
 mov (4,sp),d1                     /* original submitter's source-line tag */
 mov 11,d0
 call ic_record,[d2,d3,a2,a3],24
 IC_RETURN ic_submit_replay
ic_reply_select:
 IC_SELECT a3,d1,ic_reply_replay
 IC_SAVE
 mov a3,a0
 mov d2,d1                         /* native transport status after parsing */
 mov 12,d0
 call ic_record,[d2,d3,a2,a3],24
 IC_RETURN ic_reply_replay

ic_record:
 add -28,sp
 mov a0,a2
 mov d0,d3
 movhu (12,a2),d2
 mov d2,(4,sp)                     /* preserve request type flags */
 extbu d2
 .ifdef OM3_IS_GUARDED_SERIES
 mov d1,(24,sp)
 call im_observe,[d2,d3,a2,a3],24
 mov (24,sp),d1
 .endif
 mov (a2),d0
 mov d0,(8,sp)                     /* native completion callback */
 clr d0
 mov d0,(12,sp)
 mov d0,(16,sp)
 mov d0,(20,sp)
 mov d0,(24,sp)
 cmp 12,d3
 beq ic_result
 mov d1,(24,sp)
 cmp 8,d2
 beq ic_byte_args
 cmp 16,d2
 beq ic_byte_args
 cmp 11,d2
 beq ic_xyz
 cmp 12,d2
 bne ic_publish
 bra ic_xy
ic_xyz:
 movhu (20,a2),d0
 exth d0
 mov d0,(20,sp)
ic_xy:
 movhu (16,a2),d0
 exth d0
 mov d0,(12,sp)
 movhu (18,a2),d0
 exth d0
 mov d0,(16,sp)
 bra ic_publish
ic_byte_args:
 movbu (16,a2),d0
 mov d0,(12,sp)
 movbu (17,a2),d0
 mov d0,(16,sp)
 bra ic_publish
ic_result:
 exthu d1
 mov d1,(12,sp)
 mov -1,d0
 mov d0,(16,sp)                    /* no valid result byte by default */
 cmp 0,d1
 bne ic_publish
 cmp 9,d2
 beq 1f
 cmp 11,d2
 beq 1f
 cmp 12,d2
 bne ic_publish
1:
 movbu (14,a2),d0                  /* only these reply parsers write +14 */
 mov d0,(16,sp)
ic_publish:
 .ifdef OM3_IS_TRAVEL_TEST
 /* Stock move submissions and their successful replies are redundant for
  * the first-frame probe. Keep the tagged setup, home and all faults. */
 cmp 12,d2
 bne .Lic_a5_keep
 mov (8,sp),d0
 cmp 0x60176805,d0
 bne .Lic_a5_keep
 cmp 11,d3
 beq .Lic_a4_done
 mov (12,sp),d0
 mov (16,sp),d1
 or d1,d0
 beq .Lic_a4_done
.Lic_a5_keep:
 .endif
 .ifdef OM3_IS_MOSAIC_TEST
 /* Keep all submits, every nonzero result, setup and cleanup. The A4
  * state machine has already processed each in-burst acknowledgement. */
 cmp 12,d3
 bne .Lic_a4_keep
 cmp 12,d2
 bne .Lic_a4_keep
 mov (8,sp),d0
 cmp 0x60176805,d0
 bne .Lic_a4_keep
 mov (12,sp),d0
 mov (16,sp),d1
 or d1,d0
 cmp 0,d0
 beq .Lic_a4_done
.Lic_a4_keep:
 .endif
 mov d3,d0
 mov a2,d1
 mov sp,a0
 add 4,a0
 call it_tap,[d2,d3,a2,a3],24
.Lic_a4_done:
 add 28,sp
 ret [d2,d3,a2,a3],24

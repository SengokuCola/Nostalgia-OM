.ifdef OM3_IS_TRAVEL_TEST
/* Preserve the interrupted stock registers while publishing a diagnostic. */
.macro A5_NOTE reason, lhs, rhs
 add -36,sp
 mov d0,(4,sp)
 mov d1,(8,sp)
 mov a0,(12,sp)
 mov a1,(16,sp)
 mov \lhs,(24,sp)
 mov \rhs,(28,sp)
 mov mdr,d0
 mov d0,(20,sp)
 mov \reason,d0
 mov d0,(32,sp)
 mov sp,a0
 add 24,a0
 call a5_fault_note,[d2,d3,a2,a3],24
 mov (20,sp),d0
 mov d0,mdr
 mov (16,sp),a1
 mov (12,sp),a0
 mov (8,sp),d1
 mov (4,sp),d0
 add 36,sp
.endm
.endif

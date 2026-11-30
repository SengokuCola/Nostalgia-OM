/* One aligned native Y0 Cb Y1 Cr row from registered source fragments.
 * call mosaic_compose_row,[d2,d3,a2,a3],16
 * a0: read-only aligned descriptor, a1: aligned destination buffer.
 * Descriptor words: output width, span count, destination capacity in bytes,
 * then {source row address, native width, first pixel, count} per span.
 * Widths are even (2..8192); source addresses are word-aligned. Spans have
 * positive length, may start or end on odd pixels and exactly cover the row.
 * The caller supplies mapped source/descriptor storage and an exclusive
 * destination. Detect geometry, overlap and wrap errors before any pixel store.
 * d0 = 1 on success, 0 on rejection.
 */
 .ifdef OM3_SHIFT_MOSAIC_LAB
 .section .ext13,"ax"
 .else
 .text
 .endif
 .balign 4
 .global mosaic_compose_row, mosaic_row_end

 .equ ROW_DESC,0
 .equ ROW_DST,4
 .equ ROW_DST_END,8
 .equ ROW_REMAIN,12
 .equ ROW_PENDING_CB,16
 .equ ROW_PENDING_CR,20
 .equ ROW_STACK,24

mosaic_compose_row:
 add -ROW_STACK,sp
 /* Check the fixed header before calculating the full descriptor range. */
 cmp 0,a0
 beq .Lrow_invalid_head
 cmp -12,a0
 bhi .Lrow_invalid_head
 cmp 0,a1
 beq .Lrow_invalid_head
 mov a0,d0
 mov a1,d1
 or d1,d0
 btst 3,d0
 bne .Lrow_invalid_head
 mov a0,(ROW_DESC,sp)
 mov a1,(ROW_DST,sp)
 mov (a0),d0
 cmp 2,d0
 bcs .Lrow_invalid_head
 cmp 8192,d0
 bhi .Lrow_invalid_head
 btst 1,d0
 bne .Lrow_invalid_head
 mov d0,(ROW_REMAIN,sp)
 add d0,d0
 mov (8,a0),d1
 cmp d0,d1
 bcs .Lrow_invalid_head
 mov a1,d1
 add d0,d1
 bcs .Lrow_invalid_head
 mov d1,(ROW_DST_END,sp)
 mov (4,a0),d0
 cmp 1,d0
 bcs .Lrow_invalid_head
 cmp 9,d0
 bhi .Lrow_invalid_head
 mov d0,a3
 asl 4,d0
 add 12,d0
 mov a0,d2
 add d2,d0
 bcs .Lrow_invalid_head
 cmp d0,a1
 bcc .Lrow_check_spans
 cmp d1,d2
 bcc .Lrow_check_spans
.Lrow_invalid_head:
 jmp .Lrow_invalid

.Lrow_check_spans:
 mov a0,a2
 add 12,a2
.Lrow_check_one:
 mov (a2),d2
 cmp 0,d2
 beq .Lrow_invalid
 btst 3,d2
 bne .Lrow_invalid
 mov (4,a2),d0
 cmp 2,d0
 bcs .Lrow_invalid
 cmp 8192,d0
 bhi .Lrow_invalid
 btst 1,d0
 bne .Lrow_invalid
 mov d0,d3
 add d0,d0
 add d2,d0
 bcs .Lrow_invalid
 mov (ROW_DST,sp),a1
 cmp d0,a1
 bcc .Lrow_disjoint
 mov (ROW_DST_END,sp),d1
 cmp d1,d2
 bcs .Lrow_invalid
.Lrow_disjoint:
 mov (8,a2),d0
 cmp d3,d0
 bcc .Lrow_invalid
 sub d0,d3
 mov (12,a2),d1
 cmp 0,d1
 beq .Lrow_invalid
 cmp d3,d1
 bhi .Lrow_invalid
 mov (ROW_REMAIN,sp),d0
 sub d1,d0
 bcs .Lrow_invalid
 mov d0,(ROW_REMAIN,sp)
 add 16,a2
 add -1,a3
 bne .Lrow_check_one
 cmp 0,d0
 beq .Lrow_render
.Lrow_invalid:
 clr d0
 add ROW_STACK,sp
 ret [d2,d3,a2,a3],16

.Lrow_render:
 mov (ROW_DESC,sp),a2
 mov (4,a2),a3
 add 12,a2
 mov (ROW_DST,sp),a1
 clr d3                         /* 1 if a previous span provided the first pixel of this output pair */
.Lrow_span:
 mov (a2),a0
 mov (8,a2),d0
 add d0,d0
 add d0,a0
 mov (12,a2),d2
 cmp 0,d3
 bne .Lrow_finish_pair
.Lrow_bulk:
 cmp 2,d2
 bcs .Lrow_tail
 mov a0,d0
 btst 2,d0
 bne .Lrow_odd
.Lrow_even:
 mov (a0),d0                    /* complete source pair: chroma already shared */
 mov d0,(a1)
 add 4,a0
 add 4,a1
 add -2,d2
 cmp 2,d2
 bcc .Lrow_even
 bra .Lrow_tail
.Lrow_odd:
 /* Source pixels cross a native pair boundary. Use each pixel's luma and
  * average their corresponding Cb and Cr samples with round-to-nearest. */
 movbu (a0),d0
 movbu d0,(a1)
 movbu (2,a0),d0
 movbu d0,(2,a1)
 movbu (-1,a0),d0
 movbu (3,a0),d1
 add d1,d0
 inc d0
 lsr d0
 movbu d0,(1,a1)
 movbu (1,a0),d0
 movbu (5,a0),d1
 add d1,d0
 inc d0
 lsr d0
 movbu d0,(3,a1)
 add 4,a0
 add 4,a1
 add -2,d2
 cmp 2,d2
 bcc .Lrow_odd
.Lrow_tail:
 cmp 0,d2
 beq .Lrow_next
 movbu (a0),d0                  /* first pixel only; the following span supplies its partner */
 movbu d0,(a1)
 mov a0,d0
 and -4,d0
 mov d0,a0
 movbu (1,a0),d0
 mov d0,(ROW_PENDING_CB,sp)
 movbu (3,a0),d0
 mov d0,(ROW_PENDING_CR,sp)
 mov 1,d3
 bra .Lrow_next
.Lrow_finish_pair:
 movbu (a0),d0
 movbu d0,(2,a1)
 mov a0,d0
 and -4,d0
 mov d0,a0
 movbu (1,a0),d0
 mov (ROW_PENDING_CB,sp),d1
 add d1,d0
 inc d0
 lsr d0
 movbu d0,(1,a1)
 movbu (3,a0),d0
 mov (ROW_PENDING_CR,sp),d1
 add d1,d0
 inc d0
 lsr d0
 movbu d0,(3,a1)
 add 4,a1
 mov (8,a2),d0
 inc d0
 add d0,d0
 mov (a2),a0
 add d0,a0
 clr d3
 add -1,d2
 jmp .Lrow_bulk
.Lrow_next:
 add 16,a2
 add -1,a3
 beq .Lrow_ok
 jmp .Lrow_span
.Lrow_ok:
 mov 1,d0
 add ROW_STACK,sp
 ret [d2,d3,a2,a3],16
mosaic_row_end:

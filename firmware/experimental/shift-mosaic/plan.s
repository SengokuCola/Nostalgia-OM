/* Plan one scanline from registered YUV422 frames, in measured image pixels.
 * mosaic_plan_row(a0=request, a1=row descriptor) -> d0=1 on success, else 0.
 * Request, 7 words: signed crop left/top, width, height, row (crop-relative),
 * destination capacity in bytes, frame count (3 or 9). Then 6 words/frame:
 * image address, pitch in bytes, width, height, signed origin X/Y. Coordinates
 * share the crop's reference system. The caller owns all buffers and supplies
 * readable frames, a disjoint request and a writable 156-byte descriptor.
 * Frame base, pitch, request and descriptor must be four-byte aligned. Width
 * (2..8192, even) and height (1..8192) are checked for crop and sources.
 * On success descriptor = {width, count, capacity, spans[]}, each span =
 * {source row address, source width, first source pixel, pixel count}.
 * Count is published last; on failure a valid descriptor has count zero.
 *
 * For each uncovered x, select the frame that covers (x,y) and reaches
 * farthest right. Ties retain the first input. A chosen frame can never win
 * again on this row, so at most one span per input is required. A gap fails
 * the row. No pixel, device or capture state is read or written here.
 */
 .ifdef OM3_SHIFT_MOSAIC_LAB
 .section .ext13,"ax"
 .else
 .text
 .endif
 .balign 4
 .global mosaic_plan_row

 /* Stack locals followed by saved nonvolatile registers. */
 .equ MP_REQ,0
 .equ MP_DESC,4
 .equ MP_X,8
 .equ MP_RIGHT,12
 .equ MP_Y,16
 .equ MP_COUNT,20
 .equ MP_BEST_RIGHT,24
 .equ MP_BEST,28
 .equ MP_NEXT,32

mosaic_plan_row:
 add -56,sp
 mov d2,(36,sp)
 mov d3,(40,sp)
 mov a2,(44,sp)
 mov a3,(48,sp)
 mov mdr,d0
 mov d0,(52,sp)
 mov a0,(MP_REQ,sp)
 mov a1,(MP_DESC,sp)
 mov a1,d0
 cmp 0,d0
 beq .Lmp_bad_pointer
 btst 3,d0
 bne .Lmp_bad_pointer
 add 155,d0
 bcs .Lmp_bad_pointer
 clr d0
 mov d0,(4,a1)
 mov a0,d0
 cmp 0,d0
 beq .Lmp_bad_pointer
 btst 3,d0
 bne .Lmp_bad_pointer
 /* Check the fixed header before reading the count. */
 add 27,d0
 bcs .Lmp_bad_pointer
 mov (24,a0),d2
 cmp 3,d2
 beq .Lmp_three
 cmp 9,d2
 bne .Lmp_bad_pointer
 add 216,d0
 bra .Lmp_input_end
.Lmp_three:
 add 72,d0
.Lmp_input_end:
 bcs .Lmp_bad_pointer
 bra .Lmp_crop
.Lmp_bad_pointer:
 jmp .Lmp_fail

.Lmp_crop:
 mov (8,a0),d0
 cmp 2,d0
 bcs .Lmp_bad_crop
 cmp 8192,d0
 bhi .Lmp_bad_crop
 btst 1,d0
 bne .Lmp_bad_crop
 mov d0,d1
 asl d1
 mov (20,a0),d3
 cmp d1,d3
 bcs .Lmp_bad_crop
 mov (a0),d1
 mov d1,(MP_X,sp)
 add d1,d0
 cmp d1,d0
 ble .Lmp_bad_crop
 mov d0,(MP_RIGHT,sp)
 mov (12,a0),d0
 cmp 1,d0
 bcs .Lmp_bad_crop
 cmp 8192,d0
 bhi .Lmp_bad_crop
 mov (16,a0),d3
 cmp d0,d3
 bcc .Lmp_bad_crop
 mov (4,a0),d1
 add d1,d0
 cmp d1,d0
 ble .Lmp_bad_crop
 add d1,d3
 mov d3,(MP_Y,sp)
 mov a0,a2
 add 28,a2
 bra .Lmp_frame
.Lmp_bad_crop:
 jmp .Lmp_fail

 /* Validate all frame geometry and address arithmetic, including frames that
  * happen not to cover the requested row. No invalid input may supply a span. */
.Lmp_frame:
 mov (a2),d0
 cmp 0,d0
 beq .Lmp_bad_frame
 btst 3,d0
 bne .Lmp_bad_frame
 mov (8,a2),d0
 cmp 2,d0
 bcs .Lmp_bad_frame
 cmp 8192,d0
 bhi .Lmp_bad_frame
 btst 1,d0
 bne .Lmp_bad_frame
 mov (16,a2),d1
 add d0,d1
 mov (16,a2),d3
 cmp d3,d1
 ble .Lmp_bad_frame
 asl d0
 mov (4,a2),d1
 btst 3,d1
 bne .Lmp_bad_frame
 cmp d0,d1
 bcs .Lmp_bad_frame
 mov (12,a2),d0
 cmp 1,d0
 bcs .Lmp_bad_frame
 cmp 8192,d0
 bhi .Lmp_bad_frame
 mov (20,a2),d3
 add d0,d3
 mov (20,a2),d1
 cmp d1,d3
 ble .Lmp_bad_frame
 add -1,d0
 mov (4,a2),d1
 mulu d1,d0
 mov mdr,d1
 cmp 0,d1
 bne .Lmp_bad_frame
 mov (a2),d1
 add d1,d0
 bcs .Lmp_bad_frame
 mov (8,a2),d1
 asl d1
 add -1,d1
 add d1,d0
 bcs .Lmp_bad_frame
 add 24,a2
 add -1,d2
 bne .Lmp_frame
 bra .Lmp_scan_start
.Lmp_bad_frame:
 jmp .Lmp_fail

.Lmp_scan_start:
 clr d0
 mov d0,(MP_COUNT,sp)
 mov (MP_DESC,sp),a3
 add 12,a3
 mov a3,(MP_NEXT,sp)
.Lmp_span:
 mov (MP_REQ,sp),a2
 mov (24,a2),d2
 add 28,a2
 mov (MP_X,sp),d0
 mov d0,(MP_BEST_RIGHT,sp)
 clr d1
 mov d1,(MP_BEST,sp)
.Lmp_candidate:
 mov (MP_Y,sp),d3
 mov (20,a2),d1
 cmp d1,d3
 blt .Lmp_skip
 mov (12,a2),d0
 add d0,d1
 cmp d1,d3
 bge .Lmp_skip
 mov (MP_X,sp),d3
 mov (16,a2),d1
 cmp d1,d3
 blt .Lmp_skip
 mov (8,a2),d0
 add d0,d1
 mov (MP_BEST_RIGHT,sp),d0
 cmp d0,d1
 ble .Lmp_skip
 mov d1,(MP_BEST_RIGHT,sp)
 mov a2,(MP_BEST,sp)
.Lmp_skip:
 add 24,a2
 add -1,d2
 bne .Lmp_candidate
 mov (MP_BEST,sp),a2
 cmp 0,a2
 beq .Lmp_fail

 mov (MP_NEXT,sp),a3
 mov (MP_Y,sp),d0
 mov (20,a2),d1
 sub d1,d0
 mov (4,a2),d1
 mulu d1,d0
 mov (a2),d1
 add d1,d0
 mov d0,(a3)
 mov (8,a2),d0
 mov d0,(4,a3)
 mov (MP_X,sp),d3
 mov (16,a2),d1
 mov d3,d0
 sub d1,d0
 mov d0,(8,a3)
 mov (MP_BEST_RIGHT,sp),d0
 mov (MP_RIGHT,sp),d1
 cmp d1,d0
 ble .Lmp_clipped
 mov d1,d0
.Lmp_clipped:
 mov d0,(MP_X,sp)
 sub d3,d0
 mov d0,(12,a3)
 add 16,a3
 mov a3,(MP_NEXT,sp)
 mov (MP_COUNT,sp),d0
 inc d0
 mov d0,(MP_COUNT,sp)
 mov (MP_X,sp),d3
 cmp d1,d3
 beq .Lmp_publish
 jmp .Lmp_span

.Lmp_publish:
 mov (MP_REQ,sp),a0
 mov (MP_DESC,sp),a1
 mov (8,a0),d1
 mov d1,(a1)
 mov (20,a0),d1
 mov d1,(8,a1)
 mov d0,(4,a1)
 mov 1,d0
 bra .Lmp_return
.Lmp_fail:
 clr d0
.Lmp_return:
 mov (52,sp),d1
 mov d1,mdr
 mov (48,sp),a3
 mov (44,sp),a2
 mov (40,sp),d3
 mov (36,sp),d2
 add 56,sp
 ret [],0
 .global mosaic_plan_end
mosaic_plan_end:

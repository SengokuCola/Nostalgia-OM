/* Offline OM-3 1.1 native bench. Only the pinned emulator harness defines
 * this symbol. No firmware hook or normal-camera entry is supplied.
 *
 * call is_step_dev_drive,[d2,d3,a2,a3],32
 * d0 = stock stage table index 6 or 7. Return d0 = stock transport status,
 * d1 = reply byte (or -1 if unavailable). -1/-1 rejects an invalid index.
 * Commanded X differs by 10 controller units while Y stays at -25. Neither
 * position is a physical centre. This entry neither owns an IS mode nor
 * restores one. A controller reply supplies no measured position.
 */
.ifdef OM3_IS_STEP_NATIVE_TEST
.section .text.is_step_dev,"ax"
.global is_step_dev_drive
is_step_dev_drive:
 cmp 6,d0
 beq 1f
 cmp 7,d0
 bne 3f
1:
 mov sp,a0
 add 4,a0
 call is_step_stock_table,[d2,d3],28
 cmp 1,d0
 bne 3f
 /* Use the same stock tuple layout as 6016bd82 -> 60175b72.
  * The real sender takes X at +0 and Y at +4 of the three-halfword row. */
 mov sp,a1
 add 4,a1
 mov sp,a0
 add 12,a0
 call is_step_stock_send,[d2,a2,a3],20
 exthu d0
 mov -1,d1
 cmp 0,d0
 bne 2f
 movbu (12,sp),d1
2:
 ret [d2,d3,a2,a3],32
3:
 mov -1,d0
 mov -1,d1
 ret [d2,d3,a2,a3],32
.endif

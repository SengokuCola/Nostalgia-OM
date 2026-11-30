/* OM-3 1.1. Advance one manually released, ordinary still at a verified pose.
 * The caller is the single owner of a 20-byte zeroed state (see offsets below).
 * Call only after capture/record queues from a previous run have drained. Feed
 * serialized observations with the EXIF counter sampled at each observation.
 * The worker decides when to arm after verifying the new pose and ordinary
 * single-shot RAW+JPEG mode (no in-camera composite). The photographer uses
 * the shutter. A filename suffix alone cannot identify composite RAW files.
 *
 * step_shot_event(a0=state, d0=event, d1=lg_np, a1=DCF key on ORF else 0).
 * Return d0 = current phase: 0 idle, 1 ready for shutter, 2 waiting for
 * confirmations, 3 saved, 4 failed. Save the accepted key at state+16
 * alongside the phase's measured pose before arming the next pose.
 * Events 3/4: normal CBS exposure start/end. 10: successful native 4097
 * recorder completion with a file written (IS-T1's kind 10). 11: arm.
 * 12: successful ORF registration, via step_registered_orf below. 13: abort
 * (includes loss of pose, queue loss, timeout or native recorder error).
 * Each invocation: call ..., [d2,d3,a2,a3],16.
 */
 .ifdef OM3_IS_STEP
 .section .ext13,"ax"
 .else
 .text
 .endif
 .equ SH_PHASE,   0
 .equ SH_BASE,    4
 .equ SH_FLAGS,   8
 .equ SH_ORF,    12
 .equ SH_LAST,   16
 .global step_shot_event, step_registered_orf
step_shot_event:
 mov a0,a2
 mov (SH_PHASE,a2),d2
 cmp 11,d0
 beq .Lsh_arm
 cmp 1,d2
 beq .Lsh_active
 cmp 2,d2
 bne .Lsh_out
.Lsh_active:
 cmp 13,d0
 beq .Lsh_fail
 cmp 3,d0
 beq .Lsh_start
 /* Delayed companion JPEG/recorder replies before a new exposure are
  * harmless. Only a later fresh exposure can own the next DCF key. */
 cmp 2,d2
 bne .Lsh_out
 mov (SH_BASE,a2),d3
 inc d3
 cmp 4,d0
 beq .Lsh_end
 cmp 10,d0
 beq .Lsh_rec
 cmp 12,d0
 bne .Lsh_out
 cmp 0,a1
 beq .Lsh_out                     /* not an ORF (e.g. companion JPEG) */
 mov (SH_LAST,a2),a3
 cmp a3,a1
 beq .Lsh_out                     /* previous registration arriving late */
 cmp d1,d3
 bne .Lsh_fail
 mov (SH_ORF,a2),a3
 cmp a1,a3
 beq .Lsh_out                     /* repeat of the same registration */
 cmp 0,a3
 bne .Lsh_fail                    /* two ORFs in one manual exposure */
 mov a1,(SH_ORF,a2)
 mov 4,d0
 bra .Lsh_set
.Lsh_rec:
 cmp d1,d3
 beq .Lsh_fresh_rec
 mov (SH_BASE,a2),d3
 cmp d1,d3
 bne .Lsh_fail
 bra .Lsh_out                     /* prior recorder acknowledgement */
.Lsh_fresh_rec:
 mov 2,d0
 bra .Lsh_set
.Lsh_end:
 cmp d1,d3
 beq .Lsh_have_end
 mov (SH_BASE,a2),d3              /* EXIF fill can also follow CBS end */
 cmp d1,d3
 bne .Lsh_fail
.Lsh_have_end:
 mov (SH_FLAGS,a2),d3
 btst 1,d3
 bne .Lsh_fail
 mov 1,d0
.Lsh_set:
 mov (SH_FLAGS,a2),d3
 or d0,d3
 mov d3,(SH_FLAGS,a2)
 cmp 7,d3
 bne .Lsh_out
 mov (SH_ORF,a2),d0
 mov d0,(SH_LAST,a2)
 mov 3,d2
 bra .Lsh_phase
.Lsh_arm:
 cmp 0,d2
 beq .Lsh_arm_ok
 cmp 3,d2
 bne .Lsh_out
.Lsh_arm_ok:
 mov d1,(SH_BASE,a2)
 clr d0
 mov d0,(SH_FLAGS,a2)
 mov d0,(SH_ORF,a2)
 mov 1,d2
 bra .Lsh_phase
.Lsh_start:
 cmp 1,d2
 bne .Lsh_fail
 mov (SH_BASE,a2),d0
 cmp d1,d0
 bne .Lsh_fail
 mov 2,d2
 bra .Lsh_phase
.Lsh_fail:
 mov 4,d2
.Lsh_phase:
 mov d2,(SH_PHASE,a2)
.Lsh_out:
 mov d2,d0
 ret [d2,d3,a2,a3],16

/* Read immediately while the file-service reply owns the message. E147
 * FILECLBK reply link 0x608cfa6c; d0=status, a0=message. On a successful
 * ordinary .ORF registration return (DCF folder << 16) | DCF number. Ignore
 * other file operations, failures, empty/unallocated files and other suffixes.
 * Intended for the one physical slot of an OM-3. Pass only copied integers
 * on to the serialized worker, never these borrowed firmware pointers. */
step_registered_orf:
 exthu d0
 cmp 0,d0
 bne .Lsh_no_file
 cmp 0,a0
 beq .Lsh_no_file
 mov (8,a0),d0
 cmp 0x33,d0
 bne .Lsh_no_file
 mov (12,a0),a0
 cmp 0,a0
 beq .Lsh_no_file
 mov (24,a0),a0
 cmp 0,a0
 beq .Lsh_no_file
 movbu (20,a0),d0
 cmp 79,d0
 bne .Lsh_no_file
 movbu (21,a0),d0
 cmp 82,d0
 bne .Lsh_no_file
 movbu (22,a0),d0
 cmp 70,d0
 bne .Lsh_no_file
 mov (48,a0),d0
 cmp 0,d0
 beq .Lsh_no_file
 mov (44,a0),d0
 cmp 2,d0
 bcs .Lsh_no_file
 movhu (38,a0),d1
 cmp 1,d1
 bcs .Lsh_no_file
 cmp 9999,d1
 bhi .Lsh_no_file
 mov (8,a0),a0
 cmp 0,a0
 beq .Lsh_no_file
 movhu (22,a0),d0
 cmp 100,d0
 bcs .Lsh_no_file
 cmp 999,d0
 bhi .Lsh_no_file
 asl 16,d0
 or d1,d0
 ret [d2,d3,a2,a3],16
.Lsh_no_file:
 clr d0
 ret [d2,d3,a2,a3],16

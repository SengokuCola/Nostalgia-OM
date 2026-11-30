/* OM-3 experimental shifted still sequence. Positions are signed offsets in
 * native image pixels relative to the first exposure. They are never motor
 * commands. The shooting service owns metering, motion and file completion.
 *
 * mosaic_step(a0=state, d0=event, d1=ticket, a1=measured XY for AT_TARGET).
 * Returns 1 if consumed, 0 if stale or inapplicable. One serialized caller.
 * The driver dispatches an action only on an accepted transition. See README.
 */
 .ifdef OM3_SHIFT_MOSAIC_LAB
 .section .ext13,"ax"
 .else
 .text
 .endif
 .balign 4
 .global mosaic_step
 .equ PHASE,0
 .equ TICKET,4
 .equ MODE,8
 .equ SAVED_COUNT,12
 .equ TARGET_X,16
 .equ TARGET_Y,20
 .equ ABORTED,24
 .equ MEASURED_X,28
 .equ MEASURED_Y,32

 .equ MOVE,1
 .equ SHOOT,2
 .equ RESTORE,3
 .equ COMPLETE,4
 .equ CANCELLED,5
 .equ RECOVERY,6
 .equ GRID,1
 .equ XPAN,2
 .equ AT_TARGET,3
 .equ FILE_SAVED,4
 .equ CANCEL,5
 .equ RESTORED,6
 .equ FAILED,7
 .equ TOLERANCE,4

mosaic_step:
 add -4,sp
 mov d0,(sp)
 mov (TICKET,a0),d0
 cmp d1,d0
 beq .Lticket_ok
 add 4,sp
 bra .Lignored
.Lticket_ok:
 mov (sp),d0
 add 4,sp
 mov (PHASE,a0),d1
 cmp GRID,d0
 beq .Lstart
 cmp XPAN,d0
 beq .Lstart
 cmp AT_TARGET,d0
 beq .Lposition_event
 cmp FILE_SAVED,d0
 bne 1f
 jmp .Lfile_saved
1:
 cmp CANCEL,d0
 bne 1f
 jmp .Lcancel
1:
 cmp RESTORED,d0
 bne 1f
 jmp .Lrestored
1:
 cmp FAILED,d0
 bne .Lignored
 jmp .Lfailed
.Lignored:
 clr d0
 retf [],0

.Lstart:
 cmp 0,d1
 beq .Lnew
 cmp COMPLETE,d1
 beq .Lnew
 cmp CANCELLED,d1
 bne .Lignored
.Lnew:
 mov d0,(MODE,a0)
 clr d0
 mov d0,(ABORTED,a0)
 mov d0,(SAVED_COUNT,a0)
 mov d0,(MEASURED_X,a0)
 mov d0,(MEASURED_Y,a0)
 jmp .Lnext_target

.Lposition_event:
 cmp MOVE,d1
 bne .Lignored
 cmp 0,a1
 bne 1f
 jmp .Labort
1:
 /* Compare the reading against bounded targets, so extreme or corrupt
  * readings cannot overflow an absolute-difference calculation. */
 mov (TARGET_X,a0),d0
 mov (a1),d1
 add -TOLERANCE,d0
 cmp d0,d1
 blt .Lbad_pose
 add TOLERANCE*2,d0
 cmp d0,d1
 bgt .Lbad_pose
 mov (TARGET_Y,a0),d0
 mov (4,a1),d1
 add -TOLERANCE,d0
 cmp d0,d1
 blt .Lbad_pose
 add TOLERANCE*2,d0
 cmp d0,d1
 bgt .Lbad_pose
 mov d1,(MEASURED_Y,a0)
 mov (a1),d0
 mov d0,(MEASURED_X,a0)
 mov SHOOT,d0
 jmp .Laccept
.Lbad_pose:
 jmp .Labort

.Lfile_saved:
 cmp SHOOT,d1
 bne .Lignored_late
 mov (SAVED_COUNT,a0),d0
 inc d0
 mov d0,(SAVED_COUNT,a0)
 mov (MODE,a0),d1
 cmp XPAN,d1
 bne .Lgrid_count
 cmp 3,d0
 beq .Lhome
 bra .Lnext_target
.Lgrid_count:
 cmp 9,d0
 beq .Lhome
.Lnext_target:
 mov (MODE,a0),d1
 mov mosaic_grid,a1
 cmp GRID,d1
 beq .Lindex_pose
 mov mosaic_xpan,a1
.Lindex_pose:
 mov (SAVED_COUNT,a0),d0
 asl 3,d0
 add d0,a1
 mov (a1),d0
 mov d0,(TARGET_X,a0)
 mov (4,a1),d0
 mov d0,(TARGET_Y,a0)
 mov MOVE,d0
 bra .Laccept

.Lfailed:
 cmp MOVE,d1
 beq .Labort
 cmp SHOOT,d1
 beq .Labort
 cmp RESTORE,d1
 bne .Lignored_late
 mov 1,d0
 mov d0,(ABORTED,a0)
 mov RECOVERY,d0
 bra .Laccept
.Lcancel:
 cmp MOVE,d1
 beq .Labort
 cmp SHOOT,d1
 beq .Labort
 cmp RECOVERY,d1
 bne .Lignored_late
.Labort:
 mov 1,d0
 mov d0,(ABORTED,a0)
.Lhome:
 clr d0
 mov d0,(TARGET_X,a0)
 mov d0,(TARGET_Y,a0)
 mov RESTORE,d0
 bra .Laccept
.Lrestored:
 cmp RESTORE,d1
 bne .Lignored_late
 mov (ABORTED,a0),d0
 cmp 0,d0
 bne .Lcancelled
 mov COMPLETE,d0
 bra .Laccept
.Lcancelled:
 mov CANCELLED,d0
.Laccept:
 mov d0,(PHASE,a0)
 mov (TICKET,a0),d1
 inc d1
 mov d1,(TICKET,a0)
 mov 1,d0
 retf [],0
.Lignored_late:
 clr d0
 retf [],0

/* The first frame is an unshifted registration and exposure reference.
 * Subsequent grid points follow the perimeter. The production adapter must
 * validate the whole requested envelope before starting either sequence. */
 .balign 4
mosaic_grid:
 .long 0,0, -455,0, -455,-455, 0,-455, 455,-455
 .long 455,0, 455,455, 0,455, -455,455
mosaic_xpan:
 .long 0,0, -455,0, 455,0
 .global mosaic_end
mosaic_end:

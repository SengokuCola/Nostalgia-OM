/* E068 2.6 Fn picker. Keep the 20-roll cursor private. Camera PRM 9481
   always contains a normal 1..12 value, including while browsing. */
.text
.set state,0xaf1b7f00
.set slots,state+4
.set active,state+12
.set before,state+24
.set current,state+28
.set ready,state+0xd0
.set last,state+0xe4
.set delta,state+0xe8
.set last_ev,state+0xec
.set saved,0x601da7f4
.set identity,0xaf634008
.set name_table,0xaf634520
.set prototype,0x6f33444c+6*104
.set tag,0x38424c46
.set one,0x534c4f54

/* The surrounding Fn body owns a 40-byte frame. The original calls
   instruction returns 0 on OK, nonzero on cancellation. */
    mov a0,a2
    call begin,[d2,d3,a2,a3],20
    mov a2,a0
    calls menu
    mov d0,d3
    call finish,[d2,d3,a2,a3],20
    mov d3,d0
    jmp menu_return

/* The stock multi-value setter takes a pointer, not a scalar. */
.org 0x80
    call movement,[d2,d3,a2,a3],24
    jmp move_return
movement:
    cmp 174,d0
    bne delegate
    mov (active),d1
    cmp tag,d1
    bne delegate
    mov (0x6f477c54),d1
    cmp 2,d1
    bne delegate
    movhu (0x60244c16),d1
    cmp 174,d1
    bne delegate
    mov a0,a2
    mov (a0),d0
    call navigate,[d2,d3,a2,a3],20
    mov d0,(a2)
    mov a2,a0
    mov 174,d0
delegate:
    jmp set_multi

/* The stock loader counts 0..6 accepted files. A private invocation
   uses a tagged frame to terminate after exactly one validation. */
.org 0x100
    mov (52,sp),d0
    cmp one+1,d0
    beq accepted
    cmp one,d0
    beq rejected
    add 44,a3
    cmp 0x6f1b4208,a3
    jmp loop_test
accepted:
    call flush,[],4
    clr d0
    bra complete
rejected:
    mov 1,d0
complete:
    add 60,sp
    ret [d2,d3,a2,a3],20

.org 0x140
begin:
    clr d0
    mov d0,(active)
    mov d0,(delta)
    mov d0,(last_ev)
    mov d0,(gui)
    mov d0,(filmbox_ok_hold)
    mov d0,(filmbox_fn_seen)
    /* Only activate the 20-roll Film Library when opened via Fn = Film Box (175). */
    mov (0xaf5e7ff4),d1
    cmp 0x46424f58,d1
    bne plain
    movbu (state),d1
    cmp 1,d1
    bne plain
    /* A user-specified SLOTS.TXT or native LUT keeps the fixed menu. */
    movhu (state+10),d1
    cmp 65535,d1
    bne plain
    movhu (0x602090cc),d1
    cmp 0,d1
    beq plain
    mov 174,d0
    call get_info,[d2,d3],12
    add -1,d0
    cmp 11,d0
    bhi plain
    inc d0
    mov d0,(before)
    mov d0,(current)
    cmp 7,d0
    bcc start_on
    /* Opened from a stock Picture Mode (1..6): match OM-3 Film Box exactly!
       Snapshot stock mode, set filmbox_off=1 (B&W), and browse without
       clobbering live view until the user long-presses OK to turn ON. */
    mov d0,(filmbox_stock)
    mov 1,d1
    mov d1,(filmbox_off)
    movbu (last),d0
    cmp 19,d0
    bls start_browse
    clr d0
    bra start_browse
start_on:
    clr d1
    mov d1,(filmbox_off)
    mov (filmbox_stock),d1
    add -1,d1
    cmp 5,d1
    bls 1f
    mov 2,d1
    mov d1,(filmbox_stock)
1:
    add -7,d0
    mov slots,a0
    movbu (d0,a0),d0
    cmp 19,d0
    bhi plain
start_browse:
    mov d0,(cursor)
    mov tag,d1
    mov d1,(active)
    call present,[d2,d3,a2,a3],20
plain:
    ret [d2,d3,a2,a3],20

/* Use the actual event. A reopened GUI can propose a value relative
   to the previous screen's highlight instead of the saved PRM value. */
navigate:
    mov d0,d3
    add -1,d0
    cmp 11,d0
    bhi unchanged
    mov (current),d2
    mov (delta),d1
    clr d0
    mov d0,(delta)
    cmp 0,d1
    bne advance
    mov d3,d1
    sub d2,d1
    cmp 6,d1
    ble 1f
    add -12,d1
1:
    cmp -6,d1
    bge 1f
    add 12,d1
1:
advance:
    mov (cursor),d0
    add d1,d0
1:
    cmp 0,d0
    bge 2f
    add 20,d0
    bra 1b
2:
    cmp 20,d0
    bcs 3f
    add -20,d0
    bra 2b
3:
    mov d0,(cursor)
    mov (filmbox_off),d1
    cmp 0,d1
    bne nav_off
    and 3,d0
    mov color_modes,a0
    movbu (d0,a0),d3
    bra nav_show
nav_off:
    mov (filmbox_stock),d3
    add -1,d3
    cmp 5,d3
    bls 4f
    mov 1,d3
4:
    inc d3
nav_show:
    mov d3,(current)
    call present,[d2,d3,a2,a3],20
unchanged:
    mov d3,d0
    ret [d2,d3,a2,a3],20
color_modes:
    .byte 7,9,10,12

finish:
    mov d0,d3
    mov (filmbox_ok_hold),d0
    cmp 1,d0
    bne 1f
    mov 6,d0
    clr d1
    call set_timer,[d2,d3],12
1:
    clr d0
    mov d0,(filmbox_ok_hold)
    mov d0,(gui)
    mov (active),d1
    mov d0,(active)
    cmp tag,d1
    bne closed
    cmp 0,d3
    beq commit
    mov (last_ev),d0
    cmp 0x02000100,d0
    beq commit
    cmp 0x02000102,d0
    bne restore
commit:
    mov (filmbox_off),d0
    cmp 0,d0
    bne commit_off
    mov (current),d2
    cmp 7,d2
    bcs closed
    movhu (0x602090cc),d0
    cmp 0,d0
    beq restore
    mov (cursor),d3
    cmp 19,d3
    bhi restore
    mov d3,d0
    and 3,d0
    mov color_modes,a0
    movbu (d0,a0),d2
    mov d2,d0
    add -7,d0
    mov d3,d1
    call install,[d2,d3,a2,a3],20
    cmp 0,d0
    bne restore
    mov d2,d0
    add -7,d0
    mov slots,a0
    movbu d3,(d0,a0)
    movbu d3,(last)
    call remember,[d2,d3,a2,a3],20
    bra update
commit_off:
    mov (cursor),d3
    cmp 19,d3
    bhi 2f
    movbu d3,(last)
2:
    mov (filmbox_stock),d2
    add -1,d2
    cmp 5,d2
    bls 3f
    mov 1,d2
3:
    inc d2
    bra update
restore:
    mov (before),d2
    clr d0
    cmp 7,d2
    bcc 4f
    mov 1,d0
4:
    mov d0,(filmbox_off)
update:
    mov d2,(current)
apply_mode:
    /* Clear active temporarily so our own set_info(174) never re-enters
       movement/navigate, and pass both Info 174 + Info 59 (monochrome flag). */
    mov (active),d3
    clr d0
    mov d0,(active)
    add -8,sp
    mov d2,(4,sp)
    clr d0
    cmp 5,d2
    bne 1f
    mov 1,d0
1:
    mov d0,(8,sp)
    mov sp,a0
    inc4 a0
    mov a0,d1
    mov 174,d0
    call set_info,[d2,d3,a2,a3],20
    add 8,sp
    mov d3,(active)
closed:
    ret [d2,d3,a2,a3],20

/* Synthetic loader frame with the same descriptor, length and stack
   offsets used at 0x6f1b3085. All SD work finishes before publication. */
install:
    mov d0,d2
    add -60,sp
    mov sp,a0
    inc4 a0
    call convert,[d2,d3,a2,a3],20
    cmp 0,d0
    bne complete_local
    mov 44,d0
    mul d2,d0
    mov 0x6f1b4100,a3
    add d0,a3
    mov one,d0
    mov d0,(52,sp)
    clr d0
    mov d0,(56,sp)
    jmp validate
complete_local:
    add 60,sp
    ret [d2,d3,a2,a3],20

/* Build a private row using the stock rail, coordinates and palette.
   A nonzero GUI id publishes the completed row and the private name. */
.org 0x400
present:
    clr d0
    mov d0,(gui)
    mov prototype,a0
    mov view,a1
    mov 26,d1
1:
    mov (a0),d0
    mov d0,(a1)
    inc4 a0
    inc4 a1
    add -1,d1
    bne 1b
    mov (cursor),d2
    mov 224,d0
    mul d2,d0
    add counters+0x40000000,d0
    mov d0,(view+88)
    mov d2,d0
    asl 4,d0
    mov name_table,a0
    add d0,a0
    mov preview+4,a1
    clr d3
letter:
    movbu (a0),d0
    cmp 0,d0
    beq ending
    cmp 32,d0
    bcs blank
    cmp 126,d0
    bhi blank
    movhu d0,(a1)
    inc a0
    add 2,a1
    inc d3
    cmp 16,d3
    bne letter
blank:
    mov preview+4,a1
    mov 45,d0
    movhu d0,(a1)
    add 2,a1
    mov 1,d3
    bra terminate
ending:
    cmp 0,d3
    beq blank
terminate:
    clr d0
    movhu d0,(a1)
    movhu d0,(2,a1)
    add 65536,d3
    mov d3,(preview)
    mov preview,d0
    mov d0,(preview-16)
    mov d2,d0
    add -1,d0
    mov view+24,a0
    call picture,[d2,d3,a2,a3],20
    mov d2,d0
    mov view+44,a0
    call picture,[d2,d3,a2,a3],20
    mov d2,d0
    inc d0
    mov view+64,a0
    call picture,[d2,d3,a2,a3],20
    mov (current),d0
    add -1,d0
    mov 104,d1
    mul d1,d0
    mov rows_base,a0
    movhu (d0,a0),d0
    mov d0,(gui)
    ret [d2,d3,a2,a3],20

picture:
    mov a0,a2
    cmp -1,d0
    bne 1f
    mov 19,d0
1:
    cmp 20,d0
    bne 1f
    clr d0
1:
    mov d0,d2
    mov ready,a1
    movbu (d2,a1),d1
    cmp 1,d1
    beq cached
    call render,[d2,d3,a2,a3],20
    mov ready,a1
    mov 1,d1
    movbu d1,(d2,a1)
cached:
    asl 12,d2
    mov tiles,a0
    add d2,a0
    mov 0x00ff8007,d0
    mov d0,(12,a2)
    mov 0x00ff00ff,d0
    mov d0,(16,a2)
    cmp view+44,a2
    beq 1f
    add 2560,a0
1:
    mov a0,(4,a2)
    ret [d2,d3,a2,a3],20

/* MODE 85D4 is a 5000-word record. BODY's five two-bank slots occupy
   0..4309. Use only words 4934/4935 just before the reserved PL-10 tail.
   Never request a flash write. Let the normal settings save persist RAM.
   Refuse an unknown descriptor, non-owned contents, or an invalid pair. */
.org 0x600
recall:
    movhu (state+10),d0
    cmp 65535,d0
    bne skip
    call get_saved,[d2,d3,a2,a3],20
    cmp 19,d0
    bhi skip
    mov (saved+4),d1
    mov (identity),d2
    cmp d1,d2
    bne skip
    movbu d0,(last)
    mov d0,d1
    and 3,d1
    mov color_modes,a0
    movbu (d1,a0),d1
    add -7,d1
    mov slots,a0
    movbu d0,(d1,a0)
skip:
    ret [d2,d3,a2,a3],20

remember:
    call get_saved,[d2,d3,a2,a3],20
    cmp -1,d0
    beq skip
    mov d3,d0
    asl 5,d0
    mov 31,d1
    sub d3,d1
    or d1,d0
    or 0x4e530800,d0
    mov (identity),d1
    mov d1,(saved+4)
    mov d0,(saved)
    ret [d2,d3,a2,a3],20

get_saved:
    mov (0x601963fc),d0
    cmp 0x138885d4,d0
    bne foreign
    mov (0x60196400),d0
    cmp 0x601d5adc,d0
    bne foreign
    mov (saved),d0
    cmp 0,d0
    bne check_saved
    mov (saved+4),d1
    cmp 0,d1
    bne foreign
    mov 20,d0
    ret [d2,d3,a2,a3],20
check_saved:
    mov d0,d1
    and 0xfffffc00,d1
    cmp 0x4e530800,d1
    bne foreign
    mov d0,d1
    and 31,d1
    lsr 5,d0
    and 31,d0
    cmp 19,d0
    bhi foreign
    add d0,d1
    cmp 31,d1
    bne foreign
    ret [d2,d3,a2,a3],20
foreign:
    mov -1,d0
    ret [d2,d3,a2,a3],20

.org 0x800
    mov d0,d3
    mov (0xaf5e7ff4),d0
    cmp 0x46424f58,d0
    bne replay
    clr d0
    mov d0,(delta)
    /* Record only real user key/dial events in last_ev so continuous background
       display/VSync/status events never clobber half-press shutter commit. */
    mov d3,d0
    and 0xfffc0000,d0
    cmp 0x02000000,d0
    bne check_fn_ev
    mov d3,(last_ev)
check_fn_ev:
    /* Pressing Fn again inside Film Box closes it cleanly on release,
       ignoring any stray release from the opening Fn press. */
    cmp 0x0200000d,d3           /* Fn press */
    beq fn_press
    cmp 0x0201000d,d3           /* Fn release */
    beq fn_release
    /* Match OM-3 Film Box: long-press OK (~700ms) toggles ON/OFF in place;
       short-press OK confirms & closes. Active only in 20-roll library mode. */
    mov (active),d0
    cmp tag,d0
    bne check_nav
    cmp 0x02000004,d3           /* OK press */
    beq ok_press
    cmp 0x02010004,d3           /* OK release */
    beq ok_release
    cmp 0x03010006,d3           /* Timer 6 expiry */
    beq timer6
    /* While OK hold is pending, NEVER cancel on background events (0xf0xxxxxx,
       0x04xxxxxx, 0x03xxxxxx). Only cancel on another physical key press or dial,
       and swallow stray arrow releases so stock 0x6f3915b3 cannot stop Timer 6. */
    mov (filmbox_ok_hold),d0
    cmp 1,d0
    bne check_nav
    mov d3,d0
    add -0x02010005,d0
    cmp 3,d0
    bls swallow_ok
    mov d3,d0
    and 0xfffc0000,d0
    cmp 0x02000000,d0
    bne replay
    mov d3,d0
    and 0xffff0000,d0
    cmp 0x02010000,d0
    beq check_nav
    clr d0
    mov d0,(filmbox_ok_hold)
    mov 6,d0
    clr d1
    call set_timer,[d2,d3],12
check_nav:
    cmp 0x02000005,d3           /* Up -> scroll prev (Left) */
    beq map_left
    cmp 0x02000007,d3           /* Left */
    beq left
    cmp 0x02000006,d3           /* Down -> scroll next (Right) */
    beq map_right
    cmp 0x02000008,d3           /* Right */
    beq right
    /* Intercept ALL 4 E-P1 dial event codes: 0x02030040 (rear control wheel),
       0x02030041 (top main dial), 0x02030042, 0x02030043. Atomically read &
       consume the pair at 0x601e5990 + idx*28 and rewrite to Left/Right. */
    mov d3,d0
    add -0x02030040,d0
    cmp 3,d0
    bhi replay
    mov 28,d1
    mulu d1,d0
    mov 0x601e5990,a0
    add d0,a0
    movhu (a0),d0               /* CCW count */
    movhu (2,a0),d1             /* CW count */
    sub d0,d1                   /* signed net clicks = CW - CCW */
    clr d0
    movhu d0,(a0)
    movhu d0,(2,a0)
    cmp 0,d1
    beq replay
    blt dial_neg
    cmp 19,d1
    ble 1f
    mov 1,d1
1:
    mov 0x02000008,d3
    bra dial_done
dial_neg:
    cmp -19,d1
    bge 2f
    mov -1,d1
2:
    mov 0x02000007,d3
dial_done:
    mov d1,(delta)
    mov 1,d0
    movbu d0,(0x60240fe4)
    jmp event_return
map_left:
    mov 0x02000007,d3
left:
    mov -1,d0
    bra save_delta
map_right:
    mov 0x02000008,d3
right:
    mov 1,d0
save_delta:
    mov d0,(delta)
replay:
    clr d0
    movbu d0,(0x60240fe4)
    jmp event_return

fn_press:
    mov (filmbox_ok_hold),d0
    cmp 1,d0
    bne 1f
    clr d0
    mov d0,(filmbox_ok_hold)
    mov 6,d0
    clr d1
    call set_timer,[d2,d3],12
1:
    mov 1,d0
    mov d0,(filmbox_fn_seen)
    bra swallow_ok
fn_release:
    mov (filmbox_fn_seen),d0
    cmp 1,d0
    bne swallow_ok
    clr d0
    mov d0,(filmbox_fn_seen)
    mov 0x02000004,d3
    mov d3,(last_ev)
    bra replay

ok_press:
    mov (filmbox_ok_hold),d0
    cmp 0,d0
    bne swallow_ok
    mov 1,d0
    mov d0,(filmbox_ok_hold)
    mov 6,d0
    mov 700,d1
    call set_timer,[d2,d3],12
swallow_ok:
    clr d0
    movbu d0,(0x60240fe4)
    jmp event_noop
ok_release:
    mov (filmbox_ok_hold),d0
    clr d1
    mov d1,(filmbox_ok_hold)
    cmp 1,d0
    bne swallow_ok
    mov 6,d0
    clr d1
    call set_timer,[d2,d3],12
    mov 0x02000004,d3
    mov d3,(last_ev)
    bra replay
timer6:
    mov (filmbox_ok_hold),d0
    cmp 1,d0
    bne replay
    call toggle_off,[d2,d3,a2,a3],20
    mov 0x04020060,d3
    bra replay

/* Toggle Film Box ON <-> OFF on OK long-press while staying inside Film Box.
   Commit the toggled mode into (before) as well (matching OM-3), so exiting
   by OK, Fn, shutter, or MENU never reverts an explicit ON/OFF toggle. */
toggle_off:
    mov 6,d0
    clr d1
    call set_timer,[d2,d3],12
    mov 5,d0
    mov 8000,d1
    call set_timer,[d2,d3],12
    mov 2,d0
    mov d0,(filmbox_ok_hold)
    mov (filmbox_off),d0
    cmp 0,d0
    bne turn_on
    mov 1,d0
    mov d0,(filmbox_off)
    mov (filmbox_stock),d2
    add -1,d2
    cmp 5,d2
    bls 1f
    mov 1,d2
1:
    inc d2
    mov d2,(before)
    mov d2,(current)
    call apply_mode,[d2,d3,a2,a3],20
    call present,[d2,d3,a2,a3],20
    ret [d2,d3,a2,a3],20
turn_on:
    movhu (0x602090cc),d0
    cmp 0,d0
    beq toggle_done
    mov (cursor),d3
    cmp 19,d3
    bhi toggle_done
    mov d3,d0
    and 3,d0
    mov color_modes,a0
    movbu (d0,a0),d2
    mov d2,d0
    add -7,d0
    mov d3,d1
    call install,[d2,d3,a2,a3],20
    cmp 0,d0
    bne toggle_done
    mov d2,d0
    add -7,d0
    mov slots,a0
    movbu d3,(d0,a0)
    movbu d3,(last)
    call remember,[d2,d3,a2,a3],20
    clr d0
    mov d0,(filmbox_off)
    mov d2,(before)
    mov d2,(current)
    call apply_mode,[d2,d3,a2,a3],20
    call present,[d2,d3,a2,a3],20
toggle_done:
    ret [d2,d3,a2,a3],20

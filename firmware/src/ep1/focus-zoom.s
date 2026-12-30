/* E068 native zoom shortcut. Only the standard live-view left release
   is routed here. Never intercept direction keys inside a picker or zoom. */
.text
.global zoom_left
zoom_left:
    movm [d2,d3,a2,a3],(sp)
    add -4,sp
    mov a0,a2
    call stock_left,[],0
    mov d0,d2
    cmp 0,d2
    bne leave
    mov 79,d0
    call info,[d2,d3],12
    cmp 252,d0
    bne leave
    /* As on a green-frame OK release, reject conflicting GUI operations.
       Info 415 is the *assignment dialog* state, cleared during shooting. */
    cmp 0x60244248,a2
    bne leave
    call blocked,[d2,d3,a2,a3],20
    exthu d0
    cmp 0,d0
    bne leave
    call current_item,[],0
    exthu d0
    cmp 2000,d0
    bne leave
    mov 41,d0
    call info,[d2,d3],12
    cmp 1,d0
    bne leave
    mov 252,d0
    call info,[d2,d3],12
    cmp 0,d0
    bne leave
    call busy,[d2],8
    exthu d0
    btst 5,d0
    bne leave
    mov 40,d0
    call info,[d2,d3],12
    cmp 8,d0
    beq leave
    cmp 11,d0
    bge leave
    mov d0,(saved)
    mov 151,d0
    call info,[d2,d3],12
    mov d0,(saved+4)
    mov 171,d0
    call info,[d2,d3],12
    mov d0,(saved+8)
    bra enter
leave:
    mov d2,d0
    ret [d2,d3,a2,a3],20
enter:
    /* Follow BODY's temporary zoom path. Leave the saved INFO page
       intact while the green-frame page owns the live controls. */
    mov 40,d0
    mov view,d1
    call temporary_view,[d2,d3,a2,a3],20
    mov 40,d0
    call info,[d2,d3],12
    cmp 8,d0
    bne leave
    mov 0x45505a4d,d0
    mov d0,(active)
    call prepare,[],4
    mov a2,a0
    mov 252,d0
    mov 4,d1
    call change,[d2,d3,a2,a3],28
    mov d0,d2
    mov 0,a0
    call refresh,[],4
    mov d2,d0
    jmp restore

/* Live loop only. The caller has already saved [d2,d3,a2,a3],20.
   Stock OK can finish the crop on press (MF assist), on release, or
   through a later event. A release handler alone cannot see all three.
   Delegate directly to the original dispatcher except during our zoom
   or a Film Box request on an otherwise stranded green frame. */
.org 0x100
zoom_dispatch:
    mov (active),d2
    cmp 0x45505a4d,d2
    beq owned
    cmp 0x6f4b1e58,a1
    bne stock
    cmp 0x0200000d,d0
    beq film
stock:
    jmp dispatch
owned:
    cmp 0x6f4b1e58,a1
    beq late
    call dispatch,[d2,d3,a2,a3],20
restore:
    mov d0,d2
    mov 252,d0
    call info,[d2,d3],12
    cmp 0,d0
    bne done
    mov 40,d0
    call info,[d2,d3],12
    cmp 8,d0
    bne clear
    mov saved,d1
    call restore_view,[],4
    mov 40,d0
    call info,[d2,d3],12
    cmp 8,d0
    beq done
clear:
    clr d0
    mov d0,(active)
done:
    mov d2,d0
    ret [d2,d3,a2,a3],20

/* A transition completed between events. Re-select the table before
   delivering the next key, so its first press still works. */
late:
    mov a0,a3
    mov d0,d3
    call restore,[d2,d3,a2,a3],20
    bra reselect

/* INFO can independently select a green frame, including across boots.
   OK and the arrows keep their factory behavior on that page. Fn 174
   requires the ordinary live table. Opt in only with the Left binding. */
film:
    mov a0,a3
    mov d0,d3
    mov 79,d0
    call info,[d2,d3],12
    cmp 252,d0
    bne reselect
    mov 71,d0
    call info,[d2,d3],12
    cmp 174,d0
    beq 1f
    cmp 175,d0
    bne reselect
1:
    mov normal,d1
    call restore_view,[],4
reselect:
    call select_keys,[],4
    mov a0,a1
    mov a3,a0
    mov d3,d0
    jmp dispatch

restore_view:
    mov 40,d0
    call set_view,[d2,d3,a2,a3],20
    mov 0x04020060,d0
    call post_event,[d2,d3,a2],32
    ret [],4
.balign 4
normal:
    .long 1,0,0
view:
    .long 8,0,0
/* Private data in the RAM-resident OE0 image, reset on boot. */
saved:
    .long 0,0,0
active:
    .long 0

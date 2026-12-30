/* E068 BODY 2.6. The value-label call in the GUI is shared. The 2.6
   one-row Fn descriptor is private to the temporary screen-39 swap.
   Draws title/counter on the 4-bit layer and rail/covers on the already-active
   256-color 8-bit layer using unused CLUT slots 80..255 (0x9be00540..0x9be007fc). */
.text
.global film_box
film_box:
    mov d0,d3
    mov a2,a3
    mov d1,d2
    call draw_label,[d2,d3,a2,a3],24   /* original label, including SD overrides */
    mov a3,d0
    cmp filmbox_val_elem,d0
    bne done
    movhu (0x60244c16),d0
    cmp 174,d0
    bne done
    mov (0x6f477c54),d0
    cmp 2,d0
    bne done
    cmp 0x1201,d3
    beq find
    cmp 0x1202,d3
    bne done
find:
    mov 0x6f33444c,a2
    mov 12,d1
    exthu d2
search:
    movhu (a2),d0
    cmp d2,d0
    beq found
    add 104,a2
    add -1,d1
    cmp 0,d1
    bne search
    bra done
found:
    /* Published only during a live Fn preview, keyed by the exact label. */
    mov (0xaf1b7f10),d0
    cmp d2,d0
    bne check_page
    mov 0xaf1b7f20,a2
check_page:
    mov d3,d0
    call resolve_page,[d2,d3],20
    cmp 0xaf03fc00,d0
    beq check8
    cmp 0xaf094200,d0
    bne done
check8:
    /* Read stock RAM shadow (0x60256a88 = 0x9be0003c) instead of write-only
       display MMIO, and match by range because real cameras subtract factory
       LCD pan (0x602565c1 * 320) from 0x60256a88. */
    mov d0,d2
    mov (0x60256a88),d0
    mov 0xaeeee400,d1
    mov 1,d3
    cmp 0xaeec0000,d0
    bcs done
    cmp 0xaef40000,d0
    bcs page8_ok
    mov 0xaef97000,d1
    mov 2,d3
    cmp 0xaefc0000,d0
    bcc done
page8_ok:
    /* Clear each of the two 8-bit OSD buffers (bit 0 = 0xaeeee400, bit 1 =
       0xaef97000) once on Film Box entry to erase stock right/bottom gray bars,
       then ensure bit 0 of 0x60256a6c / 0x9be00020 is enabled on Frame 0. */
    mov (filmbox_dirty8),d0
    and d3,d0
    beq check_en8
    mov (filmbox_dirty8),d0
    sub d3,d0
    mov d0,(filmbox_dirty8)
    mov d1,d0
    call clear_full,[d2,d3,a2,a3],140
    mov d0,d1
check_en8:
    mov (0x60256a6c),d0
    btst 1,d0
    bne draw
    or 1,d0
    mov d0,(0x60256a6c)
    mov (0x6018b108),a0
    cmp 0,a0
    beq draw
    mov d0,(a0)
draw:
    mov d2,d0
    mov a2,a0
    call draw_strip,[d2,d3,a2,a3],148
done:
    clr d0
    ret [d2,d3,a2,a3],24

/* d0 = 4-bit target page, d1 = 8-bit target page, a0 = mode row.
   Stack frame (148 bytes): (4,sp) = page8, (8,sp)..(127,sp) = 120-byte job struct,
   (128,sp) = saved current descriptor pointer. */
draw_strip:
    mov d0,d2
    mov d1,(4,sp)
    mov a0,a3
    inc4 a3

    /* Unpack the shared 8-bit rail once and clear the 12-byte built-in ready flags. */
    mov (init_flag),d0
    cmp 0x45503842,d0
    beq clut
    call unpack_rail,[d2,d3,a2,a3],20
clut:
    /* Load 176 OM-3 YCbCr+Alpha entries (desaturated to crisp B&W when filmbox_off != 0)
       only when the shadow banks do not already hold the matching color/B&W palette. */
    mov (filmbox_off),d3
    mov clut_rom,a0
    mov (28,a0),d0                      /* UI.RED: distinct Cb/Cr in color vs B&W */
    cmp 0,d3
    beq 1f
    and 0xff0000ff,d0
    or 0x00808000,d0
1:
    mov (0x60256e74+28),d1
    cmp d0,d1
    bne clut_load
    mov (192,a0),d0
    cmp 0,d3
    beq 2f
    and 0xff0000ff,d0
    or 0x00808000,d0
2:
    mov (0x60257134),d1
    cmp d0,d1
    beq clut_done
clut_load:
    mov 0x9be00540,a1
    mov 0x60256e74,a2
    mov 48,d1
1:
    mov (a0),d0
    cmp 0,d3
    beq 3f
    and 0xff0000ff,d0
    or 0x00808000,d0
3:
    mov d0,(a1)
    mov d0,(a2)
    inc4 a0
    inc4 a1
    inc4 a2
    add -1,d1
    bne 1b
    mov 0x60257134,a2
    mov 128,d1
2:
    mov (a0),d0
    cmp 0,d3
    beq 4f
    and 0xff0000ff,d0
    or 0x00808000,d0
4:
    mov d0,(a1)
    mov d0,(a2)
    inc4 a0
    inc4 a1
    inc4 a2
    add -1,d1
    bne 2b
clut_done:
    /* Composite previous/current/next covers into rail_ram before blitting so
       the rail blit updates chassis + all 3 covers atomically with zero flash. */
    mov (24,a3),a0
    mov rail_ram+966,a1
    mov 32,d0
    call composite_cover,[d2,d3,a2,a3],20
    mov (44,a3),a0
    mov rail_ram+4936,a1
    mov 48,d0
    call composite_cover,[d2,d3,a2,a3],20
    mov (64,a3),a0
    mov rail_ram+10014,a1
    mov 32,d0
    call composite_cover,[d2,d3,a2,a3],20

    /* Upload 256-byte identity LUT (op=3) using 0x6fxxxxxx (bit 31 clear,
       matching stock 0x6025cc40 because op=3 shifts (20,a0) right by 5). */
    mov sp,a2
    add 8,a2
    mov a2,a0
    call clear_job,[],4
    mov 3,d0
    movhu d0,(a2)
    mov lut_rom,d0
    mov d0,(20,a2)
    mov a2,a0
    call submit_job,[],4
    cmp 0,d0
    bne exit

    /* Select localized title record, then iterate all 6 descriptors. */
    mov 0x6f334410,a0
    mov (0xafe5f100),d0
    cmp 5,d0
    beq title
    add 20,a0
    cmp 6,d0
    beq title
    add 20,a0
title:
    mov 6,d3
item:
    mov a0,(128,sp)
    mov a2,a0
    call clear_job,[],4
    mov (128,sp),a1
    mov 1,d0
    movhu d0,(a2)
    mov 960,d0
    mov d0,(8,a2)
    mov 4,d0
    mov d0,(40,a2)
    movhu (a1),d0
    movhu d0,(14,a2)
    movhu (2,a1),d0
    movhu d0,(16,a2)
    mov (4,a1),d0
    mov d0,(20,a2)
    movhu (8,a1),d0
    movhu d0,(34,a2)
    movhu (10,a1),d1
    movhu d1,(36,a2)
    movhu (12,a1),d1
    cmp 0x8007,d1
    beq job8
    /* 4-bit type-1 glyph (title / count) */
    mov d2,(4,a2)
    mov d0,(24,a2)
    mov 2,d0
    movbu d0,(12,a2)
    mov 1,d0
    movbu d0,(28,a2)
    mov (12,a1),d0
    mov d0,(44,a2)
    mov (16,a1),d0
    mov d0,(48,a2)
    bra send
job8:
    mov (4,sp),d0
    mov d0,(4,a2)
    mov 3,d0
    movbu d0,(12,a2)
    movbu d0,(28,a2)
send:
    mov a2,a0
    call submit_job,[],4
    cmp 0,d0
    bne exit
    mov a3,a0
    cmp 0,a0
    beq exit
    add 20,a3
    add -1,d3
    cmp 0,d3
    bne item
    /* When the 20-roll Film Box library is active, append the localized
       ON/OFF + Hold-OK hint bar (matching OM-3 Film Box footer). */
    mov (0xaf1b7f0c),d0
    cmp 0x38424c46,d0
    bne exit
    mov hints_rom,a0
    mov (filmbox_off),d0
    cmp 0,d0
    beq 1f
    add 60,a0
1:
    mov (0xafe5f100),d0
    cmp 5,d0
    beq 2f
    add 20,a0
    cmp 6,d0
    beq 2f
    add 20,a0
2:
    mov 0,a3
    mov 1,d3
    bra item
exit:
    ret [d2,d3,a2,a3],148

/* Composite a 32x32 or 48x48 cover (a0) into rail_ram (a1, stride 78),
   lazily unpacking built-in faces first. d0 = width/height (32 or 48). */
composite_cover:
    mov a0,a2
    mov a1,a3
    mov d0,d2
    mov a2,d0
    mov builtin_ram,d1
    sub d1,d0
    cmp 12*4096,d0
    bcc 1f
    lsr 12,d0
    mov init_flag-16,a0
    movbu (d0,a0),d1
    cmp 1,d1
    beq 1f
    call unpack_face,[d2,d3,a2,a3],20
1:
    inc4 a2
    mov 78,d3
    sub d2,d3               /* row advance = 78 - size (46 or 30) */
    mov d2,d1               /* rows remaining */
    lsr 1,d2                /* halfwords per row (16 or 24) */
2:
    mov d2,a0
3:
    movhu (a2),d0
    movhu d0,(a3)
    add 2,a2
    add 2,a3
    add -1,a0
    cmp 0,a0
    bne 3b
    add d3,a3
    add -1,d1
    bne 2b
    ret [d2,d3,a2,a3],20

/* Unpack RLE rail -> rail_ram once and zero the 12 built-in ready flags at init_flag-16. */
unpack_rail:
    mov rail_rle,a0
    mov rail_ram,a1
    mov (a0),d0
    mov d0,(a1)
    inc4 a0
    inc4 a1
1:
    movbu (a0),d1
    inc a0
    cmp 0,d1
    beq 3f
    movbu (a0),d0
    inc a0
2:
    movbu d0,(a1)
    inc a1
    add -1,d1
    bne 2b
    bra 1b
3:
    clr d0
    mov init_flag-16,a0
    mov d0,(a0)
    mov d0,(4,a0)
    mov d0,(8,a0)
    mov 0x45503842,d0
    mov d0,(init_flag)
    ret [d2,d3,a2,a3],20

/* Unpack single built-in face d0 (0..11) using 32-bit word writes (4 pixels/store)
   and generate its 32x32 thumbnail at +2560. */
unpack_face:
    mov init_flag-16,a0
    mov 1,d1
    movbu d1,(d0,a0)
    mov d0,d1
    asl 12,d1
    add builtin_ram,d1
    mov d1,a3
    mov 580,d1
    mulu d1,d0
    add builtin_rom,d0
    mov d0,a0
    mov a3,a1
    mov 0x0702f02f,d0                  /* type=7, 48x48 */
    mov d0,(a1)
    inc4 a1
    mov a0,a2
    inc4 a0
    mov 576,d1
1:
    movbu (a0),d2
    inc a0
    mov d2,d0
    and 3,d0
    movbu (d0,a2),d3
    asl 8,d3
    mov d2,d0
    lsr 2,d0
    and 3,d0
    movbu (d0,a2),d0
    or d0,d3
    asl 8,d3
    mov d2,d0
    lsr 4,d0
    and 3,d0
    movbu (d0,a2),d0
    or d0,d3
    asl 8,d3
    lsr 6,d2
    movbu (d2,a2),d0
    or d0,d3
    mov d3,(a1)
    inc4 a1
    add -1,d1
    bne 1b
    /* Downsample 48x48 at a3+4 -> 32x32 at a3+2560 using sy=(y*3+1)>>1. */
    mov a3,a1
    add 2560,a1
    mov 0x0701f01f,d0                  /* type=7, 32x32 */
    mov d0,(a1)
    inc4 a1
    clr d3
2:
    mov d3,d0
    add d3,d0
    add d3,d0
    inc d0
    lsr 1,d0
    mov 48,d1
    mulu d1,d0
    mov a3,a0
    add 4,a0
    add d0,a0
    clr d2
3:
    mov d2,d0
    add d2,d0
    add d2,d0
    inc d0
    lsr 1,d0
    movbu (d0,a0),d0
    movbu d0,(a1)
    inc a1
    inc d2
    cmp 32,d2
    bne 3b
    inc d3
    cmp 32,d3
    bne 2b
    ret [d2,d3,a2,a3],20

/* Guarded VSync CLUT commit hook (at entry + 0x400). Replaces the 5-byte call
   at 0x6f518c58 so the stock display driver preserves our 176 OM-3 palette
   slots (80..255) while Fn Film Box is active, leaving all other screens stock. */
.org 0x480
clut_hook:
    mov (filmbox_open),d0
    cmp 0x46424f58,d0
    bne 3f
    movhu (0x60244c16),d0
    cmp 174,d0
    bne 3f
    mov (0x6f477c54),d0
    cmp 2,d0
    bne 3f
    mov clut_rom,a0
    mov 0x60256e74,a1
    mov (filmbox_off),d0
    cmp 0,d0
    bne 4f
    mov 48,d1
1:
    mov (a0),d0
    mov d0,(a1)
    inc4 a0
    inc4 a1
    add -1,d1
    bne 1b
    mov 0x60257134,a1
    mov 128,d1
2:
    mov (a0),d0
    mov d0,(a1)
    inc4 a0
    inc4 a1
    add -1,d1
    bne 2b
    bra 3f
4:
    mov 48,d1
5:
    mov (a0),d0
    and 0xff0000ff,d0
    or 0x00808000,d0
    mov d0,(a1)
    inc4 a0
    inc4 a1
    add -1,d1
    bne 5b
    mov 0x60257134,a1
    mov 128,d1
6:
    mov (a0),d0
    and 0xff0000ff,d0
    or 0x00808000,d0
    mov d0,(a1)
    inc4 a0
    inc4 a1
    add -1,d1
    bne 6b
3:
    mov 3,d0
    mov 128,d1
    mov 0x60256d34,a0
    call commit_clut,[d2,d3,a2],12
    jmp clut_return

/* Clear full 320x240 8-bit OSD surface once on Film Box entry so no stale
   8-bit menu bars appear when bit 0 of 0x9be00020 is enabled. */
clear_full:
    mov d0,d2
    mov sp,a2
    inc4 a2
    mov a2,a0
    call clear_job,[],4
    mov d2,(4,a2)
    mov 960,d0
    mov d0,(8,a2)
    mov 3,d0
    movbu d0,(12,a2)
    mov 320,d0
    movhu d0,(34,a2)
    mov 240,d0
    movhu d0,(36,a2)
    mov a2,a0
    call submit_job,[],4
    mov d2,d0
    ret [d2,d3,a2,a3],140

/* Fn release check hook (jumped from 0x6f332b37): accept both stock Picture
   Mode (174) and standalone Film Box (175). */
.org 0x5c0
fb_check:
    cmp 174,d0
    beq 1f
    cmp 175,d0
    beq 1f
    jmp check_no
1:
    jmp check_ok

/* Screen-39 entry hook (jumped from 0x6f332be0): when Fn is bound to Film Box
   (175), swap the screen-39 display list to our stripped Film Box page (no
   gui=218 right/bottom gray bars, no bottom Picture Mode icons or right
   sidebar). When Fn is bound to Picture Mode (174), keep stock 100% untouched. */
.org 0x5e0
fb_enter:
    mov 2,d0
    mov d0,(0x6f477c54)
    clr d0
    mov d0,(filmbox_open)
    mov d0,(filmbox_dirty8)
    mov d0,(filmbox_ok_hold)
    mov d0,(filmbox_fn_seen)
    mov 71,d0
    call get_info,[d2,d3],12
    exthu d0
    cmp 175,d0
    bne 1f
    mov 0x46424f58,d0
    mov d0,(filmbox_open)
    mov 3,d0
    mov d0,(filmbox_dirty8)
    mov (0x60256a6c),d0
    mov d0,(filmbox_saved_ctrl)
    mov filmbox_page_elem,d0
    mov d0,(0x6f45b350)
    mov filmbox_empty_elem,d0
    mov d0,(0x6f45e898)
    mov d0,(0x6f45f224)
    mov d0,(0x6f45bb30)
    mov d0,(0x6f45bb34)
    mov d0,(0x6f45bb88)
    mov d0,(0x6f45bb8c)
    mov d0,(0x6f45dd18)
    mov d0,(0x6f45dd1c)
1:
    jmp enter_ret

/* Screen-39 exit hook (jumped from 0x6f332c14): always restore stock screen-39
   element pointers, restore 8-bit plane enable bit, and clear active flags. */
.org 0x6a0
fb_exit:
    mov (filmbox_open),d0
    cmp 0,d0
    beq 2f
    mov (filmbox_saved_ctrl),d1
    btst 1,d1
    bne 1f
    mov (0x60256a6c),d0
    and -2,d0
    mov d0,(0x60256a6c)
    mov (0x6018b108),a0
    cmp 0,a0
    beq 1f
    mov d0,(a0)
1:
    clr d0
    mov d0,(filmbox_open)
    mov d0,(filmbox_dirty8)
    mov d0,(filmbox_ok_hold)
    mov d0,(filmbox_fn_seen)
2:
    mov 0x6f3328e8,d0
    mov d0,(0x6f45b350)
    mov 0x6f332840,d0
    mov d0,(0x6f45e898)
    mov 0x6f458514,d0
    mov d0,(0x6f45f224)
    mov 0x6f41e954,d0
    mov d0,(0x6f45bb30)
    mov 0x6f41e984,d0
    mov d0,(0x6f45bb34)
    mov 0x6f41e9f4,d0
    mov d0,(0x6f45bb88)
    mov 0x6f41ea24,d0
    mov d0,(0x6f45bb8c)
    mov 0x6f40ddcc,d0
    mov d0,(0x6f45dd18)
    mov 0x6f40de70,d0
    mov d0,(0x6f45dd1c)
    mov 13,d0
    mov d0,(0x6f477c54)
    jmp exit_ret

/* OSD command filter (jumped from 0x6f52de6e): catches ALL callers (0x6f52de66
   and 0x6f52e007). While standalone Film Box is open, suppress stock 8-bit
   command 25 resources 1561 (bottom gray bar), 1562 (right gray sidebar) and
   1563 (corner line) so Live View stays unobstructed and the centered film
   name at y=214 is never covered by the opaque 8-bit bottom bar. */
.org 0x780
osd_filter:
    mov (filmbox_open),d1
    cmp 0x46424f58,d1
    bne 1f
    movhu (a0),d1
    cmp 25,d1
    bne 1f
    mov (24,a0),d1
    add -1561,d1
    cmp 2,d1
    bhi 1f
    clr d0
    ret [d2,d3,a2,a3],72
1:
    mov a0,a2
    inc4 a2
    mov a0,a3
    mov d0,d2
    mov (a2),d0
    jmp osd_exec_cont

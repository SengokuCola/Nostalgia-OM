/* E068 BODY 2.6. The original LUT1 validator has already checked the
   printable ASCII name, its length (1..15), and the NUL terminator.
   Keep its UTF-16 copy loop and publish the font after the name is ready.
   Only FL-08 on ENU needs the original text-table update. */
.text
publish:
    movhu d0,(2,a2)
    mov (0xafe5f110),d0
    cmp 0xafe8f234,d0
    bne done
    mov (36,a3),a1
    mov (a1),d0
    mov (40,a3),d1
    cmp d1,d0
    bne done
    mov a2,(a1)
done:
    jmp loaded

/* 0x6f52bfc6 handles both OSD measurement and drawing. The caller has
   already normalized GUI identifiers to text indices. Reproduce its
   lookup and return the unmodified result outside the six film slots.
   Only d0/d1/a0/a1 are scratch. No stack or extra call frame is needed. */
.org 0x40
lookup:
    mov (4,sp),d0
    mov (16,a0),a0
    asl 4,d0
    add d0,a0
    mov (0xaf1b7f10),d1
    cmp 0,d1
    beq check_art
    add -56,d1
    asl 4,d1
    cmp d0,d1
    bne check_art
    mov 0xaf1b7f90,d0
    bra 2f
check_art:
    cmp 58*16,d0
    bcs out
    cmp 63*16,d0
    bhi out
    mov (0xaf5e7ff4),d1
    cmp 0x46424f58,d1
    bne out
    add names+0x40000000-58*16,d0
2:
    mov d0,a1
    mov (a1),a1
    mov (a1),d1
    cmp 0x10001,d1
    bcs out
    cmp 0x1000f,d1
    bhi out

    /* Preserve the active language's metrics and style, including after
       a bank switch. The returned descriptor never aliases the bank. */
    mov d0,a1
    mov (4,a0),d1
    mov d1,(4,a1)
    mov (8,a0),d1
    mov d1,(8,a1)
    mov (12,a0),d1
    mov d1,(12,a1)
    mov a1,a0
out:
    jmp text_return

/* Text IDs 58..63 correspond to ART2, ART6, ART3, ART1, ART4, ART5. */
.org 0xc0
names:
    .long 0xaf1b4238,0,0,0
    .long 0xaf1b42d8,0,0,0
    .long 0xaf1b4260,0,0,0
    .long 0xaf1b4210,0,0,0
    .long 0xaf1b4288,0,0,0
    .long 0xaf1b42b0,0,0,0

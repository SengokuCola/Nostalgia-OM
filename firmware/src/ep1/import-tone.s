/* E068 2.6. call import_tone,[d2,d3,a2,a3],20
 * a0 = OM3P record or 0, a1 = checked 20,416-byte OM4H or 0.
 * The caller owns the cleared LUT1 buffer, flags and ASCII name.
 * No card access here. A validation error returns 1 before any output. */
.text
.global import_tone
.set lut,0xaf1b4400
import_tone:
    cmp 0,a1
    beq ordinary
    jmp physical
reject:
    mov 1,d0
    ret [d2,d3,a2,a3],20

ordinary:
    cmp 0,a0
    beq reject
    mov a0,a2
    mov 36,d1
1:
    movbu (a2),d0
    extb d0
    add 5,d0
    cmp 10,d0
    bhi reject
    add 1,a2
    add -1,d1
    bne 1b
    .macro check pos,limit
    movbu (\pos,a0),d0
    extb d0
    add \limit,d0
    cmp 2*\limit,d0
    bhi reject
    .endm
    check 39,7
    check 40,7
    check 41,2
    check 44,7
    check 45,7
    check 46,7

    /* Signed Q12 level to knot gains in the same units as LookLab.
     * Midtones also displace both the shadow and highlight knot. */
    add -48,sp
    mov a0,(0,sp)
    mov steps+14,a1
    .macro level pos,dst
    movbu (\pos,a0),\dst
    extb \dst
    add \dst,\dst
    movhu (\dst,a1),\dst
    exth \dst
    .endm
    level 45,d2
    mov bend_mid,a2
    cmp 0,d2
    bne 1f
    mov bend_zero,a2
1:
    mov a2,(32,sp)
    level 44,d0
    add d2,d0
    mov 110,d1
    mul d1,d0
    asr 12,d0
    mov d0,(4,sp)
    mov 237,d0
    mul d2,d0
    asr 12,d0
    mov d0,(8,sp)
    level 46,d0
    add d2,d0
    mov 120,d1
    mul d1,d0
    asr 12,d0
    mov d0,(12,sp)

    /* bwParams in spectra/src/tone.ts: lo, cB, cW and (hi-lo)*1025. */
    clr d0
    mov d0,(16,sp)
    mov d0,(20,sp)
    mov d0,(24,sp)
    movbu (39,a0),d1
    extb d1
    cmp 0,d1
    blt 1f
    asl 3,d1
    mov d1,(16,sp)
    bra 2f
1:
    mov -12,d0
    mul d1,d0
    mov d0,(20,sp)
2:
    movbu (40,a0),d1
    extb d1
    cmp 0,d1
    bgt 1f
    mov 10,d0
    mul d0,d1
    bra 2f
1:
    mov 12,d0
    mul d1,d0
    mov d0,(24,sp)
    clr d1
2:
    add 1023,d1
    mov (16,sp),d0
    sub d0,d1
    mov 1025,d0
    mul d1,d0
    mov d0,(28,sp)

    movbu (41,a0),d0
    extb d0
    add 2,d0
    asl 9,d0
    mov contrast_curves,a2
    add d0,a2
    mov lut+16,a3
    clr d3
ordinary_pixel:
    movhu (a2),d0
    add 2,a2
    mov d0,(36,sp)
    mov d0,d1
    and 7,d1
    cmp 1023,d0
    bne 1f
    mov 8,d1
1:
    mov d1,(40,sp)
    lsr 3,d0
    mov 6,d1
    mul d1,d0
    mov (32,sp),a0
    add d0,a0
    clr d2
    mov d2,(44,sp)
    /* Blend two neighboring Q12 basis vectors at 1/8 spacing. */
    .macro bend col,amp
    movhu (\col,a0),d0
    exth d0
    movhu (6+\col,a0),d1
    exth d1
    sub d0,d1
    mov (40,sp),d2
    mul d2,d1
    asl 3,d0
    add d1,d0
    mov (\amp,sp),d1
    mul d1,d0
    mov (44,sp),d1
    add d1,d0
    mov d0,(44,sp)
    .endm
    bend 0,4
    bend 2,8
    bend 4,12
    add 16384,d0
    asr 15,d0
    mov (36,sp),d1
    add d1,d0
    .macro clip
    cmp 0,d0
    bge 1f
    clr d0
1:
    cmp 1023,d0
    ble 2f
    mov 1023,d0
2:
    .endm
    clip
    .macro cube scale
    mov d1,d2
    mul d1,d2
    lsr 10,d2
    mul d1,d2
    lsr 10,d2
    mov (\scale,sp),d1
    mul d1,d2
    lsr 10,d2
    .endm
    mov 1023,d1
    sub d0,d1
    cube 20
    sub d2,d0
    bcc 1f
    clr d0
1:
    mov d0,d1
    cube 24
    add d2,d0
    clip
    mov (28,sp),d1
    mul d1,d0
    add 0xfffff,d0
    lsr 20,d0
    mov (16,sp),d1
    add d1,d0
    .macro emit
    cmp d3,d0
    bge 1f
    mov d3,d0
1:
    mov d0,d3
    movhu d0,(a3)
    add 2,a3
    .endm
    emit
    cmp lut+528,a3
    beq wheel
    jmp ordinary_pixel

wheel:
    /* Each pair is (+gain, -gain) in Q8. The hue half of the caller's
     * cleared wheel stays neutral. ART5 has no wheel destination. */
    mov sat_gains,a1
    mov (0,sp),a2
    add 24,a2
    add 48,sp
axis:
    mov a2,a0
    clr d2
    mov 12,d3
1:
    movbu (a0),d0
    extb d0
    movhu (a1),d1
    cmp 0,d0
    bge 2f
    movhu (2,a1),d1
2:
    mul d1,d0
    add d0,d2
    add 1,a0
    inc4 a1
    add -1,d3
    bne 1b
    add 128,d2
    asr 8,d2
    cmp -80,d2
    bge 1f
    mov -80,d2
1:
    cmp 80,d2
    ble 2f
    mov 80,d2
2:
    movhu d2,(a3)
    add 2,a3
    cmp lut+540,a3
    bne axis
enable_wheel:
    movhu (lut+6),d0
    or 1,d0
    movhu d0,(lut+6)
    clr d0
    ret [d2,d3,a2,a3],20

physical:
    mov (20,a1),d0
    cmp 0x48344d4f,d0
    bne invalid
    mov a1,a0
    add 64,a0
    mov 960,d1
1:
    movhu (a0),d0
    cmp 4095,d0
    bhi invalid
    add 2,a0
    add -1,d1
    bne 1b
    bra validated
invalid:
    jmp reject
validated:
    add -40,sp
    mov a1,(0,sp)
    mov y33_positions,a2
    mov lut+16,a3
    clr d3
physical_pixel:
    /* Read only the neutral gamma ramp. No TruePic X hardware register
     * values or physical-film code from the card are ever installed. */
    mov (0,sp),a0
    mov (0,sp),a1
    movhu (a2),d0
    add d0,a0
    movhu (2,a2),d0
    add d0,a1
    movhu (4,a2),d2
    add 6,a2
    .macro channel off,dst
    movhu (\off,a0),d0
    movhu (\off,a1),d1
    sub d0,d1
    mul d2,d1
    add 2048,d1
    asr 12,d1
    add d1,d0
    mov d0,(\dst,sp)
    .endm
    channel 0,4
    channel 640,8
    channel 1280,12
    /* BT.601 full-range luma, then the two OM4H dye-coupling dY terms. */
    .macro luma
    mov (12,sp),d0
    mov 117,d1
    mul d1,d0
    mov (8,sp),d1
    mov 601,d2
    mul d2,d1
    add d1,d0
    mov (4,sp),d1
    mov 306,d2
    mul d2,d1
    add d1,d0
    add 512,d0
    lsr 10,d0
    mov d0,(16,sp)
    .endm
    luma
    mov (0,sp),a0
    add 18368,a0
    .macro chroma rgb,factor
    mov (\rgb,sp),d1
    mov (16,sp),d0
    sub d0,d1
    mov \factor,d2
    mul d2,d1
    add 0x808000,d1
    asr 16,d1
    cmp 0,d1
    bge 1f
    clr d1
1:
    cmp 255,d1
    ble 2f
    mov 255,d1
2:
    .endm
    .macro correction rgb,factor
    chroma \rgb,\factor
    asl 2,d1
    movbu (d1,a0),d0
    extb d0
    .endm
    correction 12,2303
    mov d0,(20,sp)
    add 1024,a0
    correction 4,2911
    mov (20,sp),d1
    add d1,d0
    mov 262915,d1
    mul d1,d0
    mov (16,sp),d1
    mov 16372,d2
    mul d2,d1
    add d1,d0
    add 32768,d0
    asr 16,d0
    clip
    emit
    cmp lut+528,a3
    beq finished
    jmp physical_pixel
finished:
    /* Accumulate dot and cross products over five exposure levels. */
    mov probes,a2
    clr d3
    mov d3,(36,sp)
probe:
    mov (0,sp),a1
    .macro sample row,base,dst
    movhu (\row,a1),d0
    exth d0
    movhu (a2),d1
    mul d1,d0
    movhu (\row+2,a1),d2
    exth d2
    movhu (2,a2),d1
    mul d1,d2
    add d2,d0
    movhu (\row+4,a1),d2
    exth d2
    movhu (4,a2),d1
    mul d1,d2
    add d2,d0
    /* Matrix Q8 x probe Q8 gives a Q16 gamma knot position. Bound
     * before addressing even if the CRC-valid file is ill-conditioned. */
    cmp 0,d0
    bge 1f
    clr d0
1:
    cmp 0xfeffff,d0
    ble 2f
    mov 0xfeffff,d0
2:
    cmp 65536,d0
    bge 3f
    asl 6,d0
    add 0x1000000,d0
3:
    mov d0,d2
    exthu d2
    lsr 16,d0
    add d0,d0
    mov a1,a0
    add d0,a0
    movhu (\base,a0),d0
    /* Fine shadow knot 319 wraps to main knot 1. */
    mov a0,d1
    sub a1,d1
    cmp 638,d1
    bne 4f
    mov a1,a0
4:
    movhu (\base+2,a0),d1
    sub d0,d1
    mul d2,d1
    add 32768,d1
    asr 16,d1
    add d1,d0
    mov d0,(\dst,sp)
    .endm
    sample 0,64,4
    sample 6,704,8
    sample 12,1344,12
    luma
    mov (0,sp),a0
    add 18368,a0
    mov a0,a1
    add 1024,a1
    chroma 12,2303
    mov d1,(20,sp)
    asl 2,d1
    add d1,a0
    chroma 4,2911
    mov d1,(24,sp)
    asl 2,d1
    add d1,a1
    /* Same signed Cb and Cr corrections as physfile.inc ph_apply_nograin. */
    .macro couple col,dst
    movbu (\col,a0),d0
    extb d0
    movbu (\col,a1),d1
    extb d1
    add d1,d0
    mov (\dst,sp),d1
    add d1,d0
    cmp 0,d0
    bge 1f
    clr d0
1:
    cmp 255,d0
    ble 2f
    mov 255,d0
2:
    mov d0,(\dst,sp)
    .endm
    couple 1,20
    couple 2,24
    movhu (6,a2),d1
    movhu (8,a2),d2
    or d2,d1
    bne project
    mov (20,sp),d1
    mov d1,(28,sp)
    mov d0,(32,sp)
    bra next_probe
project:
    mov (32,sp),d1
    sub d1,d0
    mov d0,(24,sp)
    movhu (8,a2),d1
    exth d1
    mul d1,d0
    mov (20,sp),d1
    mov (28,sp),d2
    sub d2,d1
    mov d1,(20,sp)
    movhu (6,a2),d2
    exth d2
    mul d2,d1
    add d1,d0
    add d0,d3
    /* Wheel sign: positive turns blue towards cyan. */
    mov (24,sp),d1
    mul d2,d1
    movhu (8,a2),d2
    exth d2
    mov (20,sp),d0
    mul d2,d0
    sub d1,d0
    mov (36,sp),d1
    add d1,d0
    mov d0,(36,sp)
next_probe:
    add 10,a2
    /* Each axis contains 20 records. Only emit at a group boundary. */
    mov a3,d1
    add -0xaf1b4610,d1
    mov 100,d0
    mul d1,d0
    add probes+200,d0
    cmp d0,a2
    beq emit_axis
    jmp probe
emit_axis:
    add 4096,d3
    asr 13,d3
    add -128,d3
    cmp -40,d3
    bge 1f
    mov -40,d3
1:
    cmp 40,d3
    ble 2f
    mov 40,d3
2:
    movhu d3,(a3)
    /* Small-angle approximation to rotation, bounded independently.
       Divide the signed perpendicular projection by the fitted gain. */
    add 128,d3
    mov (36,sp),d0
    asr 7,d0
    ext d0
    div d3,d0
    cmp -16,d0
    bge 3f
    mov -16,d0
3:
    cmp 16,d0
    ble 4f
    mov 16,d0
4:
    movhu d0,(12,a3)
    add 2,a3
    clr d3
    mov d3,(36,sp)
    cmp probes_end,a2
    beq done
    jmp probe
done:
    add 40,sp
    jmp enable_wheel

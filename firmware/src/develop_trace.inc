/* Compiled only for --develop-trace. Every producer is gated by the existing
 * DEBUG.TXT state. Three independent first-eight tables make each published
 * row immutable for the rest of this power-on, including during a log write. */
.set DT_CAP, 8
.set DT_BYTES, 128
.balign 4
dt_matrices: .space 4 + DT_CAP * DT_BYTES
dt_tones:    .space 4 + DT_CAP * DT_BYTES
dt_exifs:    .space 4 + DT_CAP * DT_BYTES

/* a2 = count, then rows, through the shared uncached alias. Returns a0 = row
 * or zero. Under the same lock as st_claim, reserve only; no image reads or
 * file work under lock. Producers publish the nonzero word at +0 last. */
dt_claim:
 mov (a2),d0
 cmp DT_CAP,d0
 bcc 3f
 clr d0
 call LOCK,[d2],8
 mov d0,d3
 mov (a2),d2
 cmp DT_CAP,d2
 bcc 2f
 mov d2,d0
 inc d0
 mov d0,(a2)
 mov d3,d0
 call UNLOCK,[d2],8
 asl 7,d2
 mov a2,a0
 add 4,a0
 add d2,a0
 mov (lg_np),d0
 mov d0,(4,a0)
 mov (USCLK),d0
 mov d0,(8,a0)
 ret [d2,d3,a2,a3],20
2:
 mov d3,d0
 call UNLOCK,[d2],8
3:
 mov 0,a0
 ret [d2,d3,a2,a3],20

/* Same input to the camera's row-normalization function as the ordinary
 * colour-mix path. The camera's stack matrix is exactly nine signed shorts. */
dt_matrix:
 cmp 0,a0
 beq 9f
 movhu (14,a0),d0
 cmp 0x1000,d0
 bne 9f
 movhu (10,a0),d2
 mov a1,a3
 mov dt_matrices+0x40000000,a2
 call dt_claim,[d2,d3,a2,a3],20
 cmp 0,a0
 beq 9f
 mov d2,(12,a0)
 mov a0,a1
 add 16,a1
 mov 9,d2
1:
 movhu (a3),d0
 mov d0,(a1)
 add 2,a3
 add 4,a1
 add -1,d2
 bne 1b
 mov 1,d0
 mov d0,(a0)
9:
 ret [d2,d3,a2,a3],20

/* Record only job-owned curve arrays. A different valid external luminance
 * pointer is reported as such but never dereferenced. The two RGB sub-tables
 * have different domains; these knots are all from the 256-entry coarse one. */
dt_tone:
 mov (4,a0),a1
 movhu (14,a1),d0
 cmp 0x1000,d0
 bne 9f
 movhu (10,a1),d2
 mov (12,a0),a3
 mov dt_tones+0x40000000,a2
 call dt_claim,[d2,d3,a2,a3],20
 cmp 0,a0
 beq 9f
 mov a0,a2
 mov d2,(12,a2)
 clr d3
 mov a3,a1
 add 1252,a1
 mov (3172,a3),d0
 cmp a1,d0
 bne 3f
 add 640,a1
 mov (3176,a3),d0
 cmp a1,d0
 bne 3f
 add 640,a1
 mov (3180,a3),d0
 cmp a1,d0
 bne 3f
 mov 1,d3
 add -1280,a1
 mov a2,a0
 add 20,a0
 mov 3,d2
1:
 call dt_knots,[],0
 add 640,a1
 add 24,a0
 add -1,d2
 bne 1b
3:
 mov (3828,a3),d0
 cmp 0,d0
 beq 5f
 or 2,d3
 mov a3,a1
 add 3832,a1
 cmp a1,d0
 bne 5f
 or 4,d3
 mov a2,a0
 add 92,a0
 call dt_knots,[],0
5:
 mov d3,(16,a2)
 mov 1,d0
 mov d0,(a2)
9:
 ret [d2,d3,a2,a3],20

dt_knots:
 .macro DT_KNOT index,field
 movhu (2*\index,a1),d0
 mov d0,(4*\field,a0)
 .endm
 DT_KNOT 0,0
 DT_KNOT 16,1
 DT_KNOT 64,2
 DT_KNOT 128,3
 DT_KNOT 241,4
 DT_KNOT 255,5
 ret [],0

dt_exif:                           /* preserves the resolved native picture mode in d0 */
 mov d0,d2
 mov dt_exifs+0x40000000,a2
 call dt_claim,[d2,d3,a2,a3],20
 cmp 0,a0
 beq 1f
 mov d2,(12,a0)
 mov 1,d0
 mov d0,(a0)
1:
 mov d2,d0
 ret [d2,d3,a2,a3],20

dt_title: .asciz "\r\nDEVTRACE v1 hex. First 8 per stage. EXIF count, microsecond clock, request key (EXIF: picture mode).\r\n"
dt_flags: .asciz "T flags: 1=RGB sampled, 2=Y present, 4=Y sampled. RGB and Y knots: 0 16 64 128 241 255. Ignore unavailable values.\r\n"
dt_m_label: .asciz "DEV M "
dt_t_label: .asciz "DEV T "
dt_e_label: .asciz "DEV E "

dt_text:
 LGS dt_title
 LGS dt_flags
 .macro DT_ROWS table,label,words
 mov \table+4+0x40000000,a3
1:
 mov (a3),d0
 cmp 0,d0
 beq 2f
 LGS \label
 mov a3,a2
 add 4,a2
 mov \words,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
2:
 add DT_BYTES,a3
 cmp \table+4+DT_CAP*DT_BYTES+0x40000000,a3
 bne 1b
 .endm
 DT_ROWS dt_matrices,dt_m_label,12
 DT_ROWS dt_tones,dt_t_label,28
 DT_ROWS dt_exifs,dt_e_label,3
 ret [d2,d3,a2,a3],24

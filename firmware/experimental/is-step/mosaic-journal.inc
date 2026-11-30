/* Called only by the existing low-priority CADLOG worker. Capture tasks
 * publish ordinary it_rows in RAM. This worker copies committed rows to
 * four bounded sessions. Each self-contained event survives a torn tail. */
.section .fb_runtime,"ax"
.balign 4
.set A4J_SIZE, 60                     /* 4 header + 10 event + 1 check words */
.set A4J_BATCH, 16
a4j_names: .long a4j_n0,a4j_n1,a4j_n2,a4j_n3
.ifdef OM3_IS_CENTER_SHIFT
.set A4J_MAGIC, 0x314a3253            /* S2J1 */
a4j_n0: .asciz "C:\\OM3MOD\\S2RUN0.BIN"
a4j_n1: .asciz "C:\\OM3MOD\\S2RUN1.BIN"
a4j_n2: .asciz "C:\\OM3MOD\\S2RUN2.BIN"
a4j_n3: .asciz "C:\\OM3MOD\\S2RUN3.BIN"
.else
.ifdef OM3_IS_SINGLE_SHOT
.set A4J_MAGIC, 0x314a3153            /* S1J1 */
a4j_n0: .asciz "C:\\OM3MOD\\S1RUN0.BIN"
a4j_n1: .asciz "C:\\OM3MOD\\S1RUN1.BIN"
a4j_n2: .asciz "C:\\OM3MOD\\S1RUN2.BIN"
a4j_n3: .asciz "C:\\OM3MOD\\S1RUN3.BIN"
.else
.ifdef OM3_IS_TRAVEL_STAGED
.set A4J_MAGIC, 0x314a3841            /* A8J1 */
a4j_n0: .asciz "C:\\OM3MOD\\A8RUN0.BIN"
a4j_n1: .asciz "C:\\OM3MOD\\A8RUN1.BIN"
a4j_n2: .asciz "C:\\OM3MOD\\A8RUN2.BIN"
a4j_n3: .asciz "C:\\OM3MOD\\A8RUN3.BIN"
.else
.ifdef OM3_IS_TRAVEL_ACK_TRACE
.set A4J_MAGIC, 0x314a3741            /* A7J1 */
a4j_n0: .asciz "C:\\OM3MOD\\A7RUN0.BIN"
a4j_n1: .asciz "C:\\OM3MOD\\A7RUN1.BIN"
a4j_n2: .asciz "C:\\OM3MOD\\A7RUN2.BIN"
a4j_n3: .asciz "C:\\OM3MOD\\A7RUN3.BIN"
.else
.ifdef OM3_IS_TRAVEL_DIAGNOSTICS
.set A4J_MAGIC, 0x314a3641            /* A6J1 */
a4j_n0: .asciz "C:\\OM3MOD\\A6RUN0.BIN"
a4j_n1: .asciz "C:\\OM3MOD\\A6RUN1.BIN"
a4j_n2: .asciz "C:\\OM3MOD\\A6RUN2.BIN"
a4j_n3: .asciz "C:\\OM3MOD\\A6RUN3.BIN"
.else
.ifdef OM3_IS_TRAVEL_TEST
.set A4J_MAGIC, 0x314a3541            /* A5J1; preserve all prior mosaic sessions */
a4j_n0: .asciz "C:\\OM3MOD\\A5RUN0.BIN"
a4j_n1: .asciz "C:\\OM3MOD\\A5RUN1.BIN"
a4j_n2: .asciz "C:\\OM3MOD\\A5RUN2.BIN"
a4j_n3: .asciz "C:\\OM3MOD\\A5RUN3.BIN"
.else
.set A4J_MAGIC, 0x314a3441            /* A4J1 */
a4j_n0: .asciz "C:\\OM3MOD\\A4RUN0.BIN"
a4j_n1: .asciz "C:\\OM3MOD\\A4RUN1.BIN"
a4j_n2: .asciz "C:\\OM3MOD\\A4RUN2.BIN"
a4j_n3: .asciz "C:\\OM3MOD\\A4RUN3.BIN"
.endif
.endif
.endif
.endif
.endif
.endif
.balign 4
a4j_state: .space 16                  /* path, session, saved rows, FILMBT gen */
.set A4JS,a4j_state+0x40000000
a4j_page: .space A4J_BATCH * A4J_SIZE
.set A4JP,a4j_page+0x40000000

/* a0 -> first fourteen little-endian u32 words; FNV-style word checksum. */
a4j_check:
 mov 0x811c9dc5,d0
 mov 0x01000193,d2
 mov 14,d3
1:
 mov (a0),d1
 xor d1,d0
 mul d2,d0
 inc4 a0
 add -1,d3
 bne 1b
 ret [d2,d3],12

/* Run once on the first committed ring data. Select an unused file or the
 * oldest of our own valid sessions. Leave unrelated/corrupt nonempty files
 * untouched. FILMBT already assigns and persists a boot generation. A
 * separate monotonic session prevents a generation collision after restoring
 * old FILMBT files. No card handle is shared with the camera or CADLOG. */
a4j_select:
 mov (J_STATE+12),d0
 cmp 0,d0
 beq 9f
 mov (J_STATE+4),d0
 mov d0,(A4JS+12)
 mov -1,d2                           /* oldest eligible generation */
 clr d3                              /* largest valid generation */
 clr d0
 mov d0,(8,sp)                       /* chosen filename */
 mov a4j_names,a2
1:
 mov (a2),a0
 mov lg_mr,a1
 call fopen,[],4
 clr d1
 cmp 0,a0
 beq 4f                              /* absent */
 mov a0,a3
 mov a3,a1
 mov A4JP,a0
 mov 1,d0
 mov A4J_SIZE,d1
 call fread,[d2,d3,a2,a3],24
 mov d0,(4,sp)
 mov a3,a0
 call fclose,[d2,a2,a3],16
 mov (4,sp),d0
 clr d1
 cmp 0,d0
 beq 4f                              /* empty file */
 cmp A4J_SIZE,d0
 bne 5f
 mov (A4JP),d0
 cmp A4J_MAGIC,d0
 bne 5f
 mov A4JP,a0
 call a4j_check,[d2,d3],12
 mov (A4JP+56),d1
 cmp d0,d1
 bne 5f
 mov (A4JP+12),d0
 cmp 0,d0
 bne 5f                              /* first event always has index 0 */
 mov (A4JP+4),d1
 cmp d3,d1
 bls 4f
 mov d1,d3
4:
 cmp d2,d1
 bcc 5f
 mov d1,d2
 mov (a2),d0
 mov d0,(8,sp)
5:
 inc4 a2
 cmp a4j_names+16,a2
 bne 1b
 mov (8,sp),d0
 cmp 0,d0
 beq 9f
 inc d3
 beq 9f                              /* cannot advance a u32 session */
 mov (A4JS+12),d1
 cmp d1,d3
 bcc 6f
 mov d1,d3
6:
 mov d3,(A4JS+4)
 mov d0,(A4JS)
9:
 ret [d2,d3,a2,a3],32

a4_journal_poll:
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 bne .La4j_early
 mov (it_count+0x40000000),d3
 cmp IT_CAP,d3
 bne 1f
 mov (it_full+0x40000000),d0
 cmp 1,d0
 bne 1f
 inc d3                              /* one explicit overflow record */
1:
 mov (A4JS+8),d2
 cmp d2,d3
 bls .La4j_early
 mov 61440,d0
 mov (MS_A),d1
 cmp d0,d1
 beq 2f
 mov (MS_B),d1
 cmp d0,d1
 beq 2f
 mov (MS_C),d1
 cmp d0,d1
 bne .La4j_early
2:
 mov (A4JS),d0
 cmp 0,d0
 bne 3f
 call a4j_select,[d2,d3,a2,a3],32
 mov (A4JS),d0
 cmp 0,d0
 bne 3f
.La4j_early:
 ret [d2,d3,a2,a3],32
3:
 mov d2,d0
 add A4J_BATCH,d0
 cmp d0,d3
 bls 4f
 mov d0,d3
4:
 mov d2,d0
 mov IT_BYTES,d1
 mul d1,d0
 mov it_rows+0x40000000,a2
 add d0,a2
 mov A4JP,a3
.La4j_pack:
 cmp IT_CAP,d2
 beq .La4j_overflow
 mov (a2),d0
 cmp 0,d0
 beq .La4j_flush                     /* count can lead publication */
 mov a2,a0
 mov a3,a1
 add 16,a1
 .rept 10
 mov (a0),d1
 mov d1,(a1)
 inc4 a0
 inc4 a1
 .endr
 bra .La4j_seal
.La4j_overflow:
 mov a3,a1
 add 16,a1
 mov 255,d0
 mov d0,(a1)
 clr d0
 .rept 9
 inc4 a1
 mov d0,(a1)
 .endr
.La4j_seal:
 mov A4J_MAGIC,d0
 mov d0,(a3)
 mov (A4JS+4),d0
 mov d0,(4,a3)
 mov (A4JS+12),d0
 mov d0,(8,a3)
 mov d2,(12,a3)
 mov a3,a0
 call a4j_check,[d2,d3],12
 mov d0,(56,a3)
 add A4J_SIZE,a3
 add IT_BYTES,a2
 inc d2
 cmp d3,d2
 bcs .La4j_pack
.La4j_flush:
 mov (A4JS+8),d0
 cmp d0,d2
 beq .La4j_done
 mov a3,d3
 sub A4JP,d3                         /* contiguous bytes to write */
 mov (A4JS),a0
 mov fb_update_mode,a1               /* r+ preserves earlier batches */
 cmp 0,d0
 bne 5f
 mov lg_mw,a1                        /* only the selected new/oldest session */
5:
 call fopen,[],4
 cmp 0,a0
 beq .La4j_done
 mov a0,a3
 mov (A4JS+8),d0
 mov A4J_SIZE,d1
 mul d1,d0
 mov 2,d1                            /* firmware SEEK_SET */
 call fseek,[d2,d3,a2,a3],20
 cmp 0,d0
 bne .La4j_close
 mov A4JP,a0
 mov a3,a1
 mov 1,d0
 mov d3,d1
 call fwrite,[d2,d3,a2,a3],24
 cmp d3,d0
 bne .La4j_close
 mov a3,a0
 call fclose,[d2,a2,a3],16
 cmp 0,d0
 bne .La4j_done
 mov d2,(A4JS+8)                     /* commit only after a full write + close */
 bra .La4j_done
.La4j_close:
 mov a3,a0
 call fclose,[d2,a2,a3],16
.La4j_done:
 ret [d2,d3,a2,a3],32

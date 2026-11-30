/* Called once in the logger's existing card task, after DEBUG.TXT opened.
 * A documented separate boot makes the mixed-position burst unambiguous. */
.section .fb_runtime,"ax"
.balign 4
ir_range_mode: .long 0
ir_range_path: .asciz "C:\\OM3MOD\\X-RANGE.TXT"
ir_range_header: .asciz "IS-A2 positive X sweep, capacity 144. Tripod targets 0,0,5,10,15,20,0,0.\r\n"
ir_check_range_marker:
 mov ir_range_path,a0
 mov lg_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq 1f
 call fclose,[d2,a2,a3],16
 mov 1,d0
 mov d0,(ir_range_mode+0x40000000)
1:
 ret [d2,a2,a3],16

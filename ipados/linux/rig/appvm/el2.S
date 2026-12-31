    .text
    adr x0, end
    mov sp, x0
    adr x0, vec
    msr vbar_el2, x0
    mov x0, #(1<<31)
    msr hcr_el2, x0
    mov x0, #3
    msr cnthctl_el2, x0
    msr cntvoff_el2, xzr
    mov x0, #0x33ff
    msr cptr_el2, x0
    mrs x0, icc_sre_el2
    orr x0, x0, #1
    orr x0, x0, #8
    msr icc_sre_el2, x0
    movz x0, #0x30d0, lsl #16
    movk x0, #0x0800
    msr sctlr_el1, x0
    mov x0, #0x3c5
    msr spsr_el2, x0
    movz x0, #0x8000, lsl #16
    msr elr_el2, x0
    isb
    eret
    .balign 2048
vec: .rept 8
    b .
    .balign 128
    .endr
h:  /* lower EL, sync */
    msr tpidr_el2, x9
    movz x9, #0x801b
    movk x9, #0xc600, lsl #16
    cmp x0, x9
    b.eq send
    add x9, x9, #1
    cmp x0, x9
    b.eq recv
    movz x9, #0x8015
    movk x9, #0xc600, lsl #16
    cmp x0, x9
    b.eq ok
    sub x9, x9, #2
    cmp x0, x9
    b.eq ok
    mrs x9, tpidr_el2
    smc #0
    eret
    .balign 128
    .rept 7
    b .
    .balign 128
    .endr
ok: mov x0, #0
    mrs x9, tpidr_el2
    eret
/* send: x3 the message: its handle, address, size kept at log[n]; the 2nd message refused once with 6 */
send:
    stp x10, x11, [sp, #-16]!
    adr x9, n
    ldr x10, [x9]
    add x11, x10, #1
    str x11, [x9]
    adr x9, log
    add x9, x9, x10, lsl #5
    ldr w11, [x3, #8]
    str x11, [x9]
    ldur w11, [x3, #28]
    str x11, [x9, #8]
    ldr w11, [x3, #36]
    str x11, [x9, #16]
    ldr x11, [x3]
    str x11, [x9, #24]
    ldp x10, x11, [sp], #16
    b ok
recv:
    stp x10, x11, [sp, #-16]!
    mov w9, #0x0221
    str w9, [x2]
    str wzr, [x2, #4]
    adr x9, n
    ldr x10, [x9]
    cmp x10, #2
    mov w9, #6
    csel w9, w9, wzr, eq
    str w9, [x2, #8]
    ldp x10, x11, [sp], #16
    b ok
    .balign 16
n:  .quad 0
    .quad 0
log: .fill 1024, 1, 0
    .fill 256,1,0
end:

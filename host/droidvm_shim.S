/* The iPadOS machine's first code in the VM (host/droidvm.c copies it to the base of the VM's lent boot region).

   The iPadOS machine is DroidVM's crosvm layout (the board UniXNU-droidvm builds its iPadOS 27 payload for), run as a
   pseudo-unprotected Gunyah VM, as DroidVM runs it: a small lent region at 0x80000000 holds only this shim and the device
   tree; the guest's RAM above it (the window, with the UEFI firmware already written at its base) is shared by the host
   after the VM starts, as memparcels this shim accepts. Gunyah starts this at the region's base, EL1, MMU off. It:
     1. finds the resource manager's message queue in the tree,
     2. waits for the host's "ready" in the hand-over page, then accepts each piece of the window (MEM_ACCEPT),
     3. makes each interrupt doorbell clear itself once delivered (as Henge's Mac shim, 0.3.99),
     4. points /memory's first range at the window, so the firmware sees the guest's real RAM,
     5. jumps to the firmware with x0 = the device tree.

   The hand-over page is an MMIO page of the host's (every load there is answered by droidvm.c, every store to its
   second half is a report it logs), so nothing here depends on caches the host and the guest might see differently.
     T[0] "HNGEIPAD", T[1] ready (non-zero once every piece is shared), T[2] pieces, T[3] window base, T[4] window size,
     T[16 + 3i] handle, address, size of piece i.
   Reports (+0x4000 + 8 n): 0 phase, 1 the piece being accepted, 2 MSGQ_SEND's result, 3 the reply's error (-1 none),
     4 ESR, 5 ELR, 6 FAR of an exception taken here, 7 queue found, 8/9 its capabilities, 10 tries, 11 doorbells done,
     12 their first error, 13 /memory rewritten (1) or not found (0).
   Phases: 1 started, 2 queue found, 3 pieces accepted, 4 tree done, 5 jumping, 0xdead stopped (a report says why).

   The resource-manager and doorbell walkers are copies of host/gunyah_shim.S's (proven on the tablet); that file is
   left as it is so the Mac's path does not change. Only single, naturally aligned loads and stores at the page. */

    .text
    .balign 4096
    .global hv_droidvm_shim_start, hv_droidvm_shim_end, hv_droidvm_shim_params
hv_droidvm_shim_start:
    adr  x1, hv_droidvm_shim_params
    ldr  x10, [x1]                      /* the hand-over page */
    ldr  x20, [x1, #8]                  /* the device tree */
    add  x9, x10, #0x4000               /* its reports */
    adr  x1, shim_stack_top
    mov  sp, x1
    adr  x1, shim_vectors
    msr  vbar_el1, x1
    isb
    mov  x0, #1
    str  x0, [x9, #0x00]

    bl   rmfind
    cbz  x28, stop                      /* no queue: nothing can be accepted */
    mov  x0, #2
    str  x0, [x9, #0x00]

    /* The host shares the window only once the VM runs: wait for its "ready" (60 s by the counter at 19.2 MHz). */
    mrs  x12, cntvct_el0
    movz x11, #0x44aa, lsl #16
    add  x11, x12, x11                  /* 0x44aa0000 = 1,152,000,000 ticks */
1:  ldr  x0, [x10, #0x08]
    cbnz x0, 2f
    mrs  x12, cntvct_el0
    cmp  x12, x11
    b.lo 1b
    b    stop
2:  ldr  x21, [x10, #0x10]              /* pieces */
    mov  x22, #0
    add  x23, x10, #0x80                /* T[16]: the pieces */
3:  cmp  x22, x21
    b.hs 6f
    str  x22, [x9, #0x08]
    ldr  x13, [x23]                     /* handle */
    ldr  x14, [x23, #8]                 /* address */
    ldr  x15, [x23, #16]                /* size */
    mov  x24, #64                       /* tries: a refusal may be for the moment */
4:  bl   accept
    cbz  x0, 5f
    subs x24, x24, #1
    b.eq stop
    mov  x0, #64
    sub  x0, x0, x24
    str  x0, [x9, #0x50]
    mrs  x12, cntvct_el0                /* 50 ms before the next */
    movz x11, #0x000e, lsl #16
    movk x11, #0xa600
    add  x11, x12, x11
7:  mrs  x12, cntvct_el0
    cmp  x12, x11
    b.lo 7b
    b    4b
5:  add  x23, x23, #24
    add  x22, x22, #1
    b    3b
6:  bl   dbfind
    mov  x0, #3
    str  x0, [x9, #0x00]

    bl   memfix
    mov  x0, #4
    str  x0, [x9, #0x00]
    ic   iallu
    tlbi vmalle1
    dsb  sy
    isb

    mov  x0, #5
    str  x0, [x9, #0x00]
    adr  x1, hv_droidvm_shim_params
    ldr  x5, [x1, #16]                  /* the firmware's entry */
    mov  x0, x20                        /* the device tree, as an arm64 image expects it */
    mov  x1, #0
    mov  x2, #0
    mov  x3, #0
    msr  vbar_el1, xzr
    isb
    br   x5

stop:
    movz x0, #0xdead
    str  x0, [x9, #0x00]
9:  wfi
    b    9b

/* ---- /memory's first range := the window (T[3], T[4]), written in place (the property keeps its length). The node
   at depth 1 whose name is "memory" or starts "memory@", its "reg" of 2 + 2 cells. Report +0x68: 1 done, 0 not found. */
memfix:
    mov  x19, x30
    ldr  w21, [x20, #8]
    rev  w21, w21                       /* off_dt_struct */
    ldr  w22, [x20, #12]
    rev  w22, w22                       /* off_dt_strings */
    add  x23, x20, x21
    add  x24, x20, x22
    mov  x25, #0                        /* depth */
    mov  x26, #0                        /* 1 inside the memory node (at depth 1) */
mfwalk:
    ldr  w0, [x23], #4
    rev  w0, w0
    cmp  w0, #1
    b.eq mfnode
    cmp  w0, #2
    b.eq mfend
    cmp  w0, #3
    b.eq mfprop
    cmp  w0, #4
    b.eq mfwalk
    b    mfnone
mfnode:
    add  x25, x25, #1
    mov  x26, #0
    cmp  x25, #2                        /* a child of the root */
    b.ne 2f
    mov  x3, x23
    adr  x6, s_memory
    bl   strpre
    cbz  w0, 2f
    ldrb w0, [x3]                       /* after "memory": its end or '@' */
    cbz  w0, 1f
    cmp  w0, #'@'
    b.ne 2f
1:  mov  x26, #1
2:  ldrb w1, [x23], #1
    cbnz w1, 2b
    add  x23, x23, #3
    bic  x23, x23, #3
    b    mfwalk
mfend:
    sub  x25, x25, #1
    mov  x26, #0
    b    mfwalk
mfprop:
    ldr  w1, [x23], #4
    rev  w1, w1
    ldr  w2, [x23], #4
    rev  w2, w2
    add  x3, x24, x2
    mov  x4, x23
    add  x5, x1, #3
    bic  x5, x5, #3
    add  x23, x23, x5
    cbz  x26, mfwalk
    cmp  w1, #16
    b.lo mfwalk
    adr  x6, s_reg
    bl   streq
    cbz  w0, mfwalk
    ldr  x0, [x10, #0x18]               /* the window's base */
    lsr  x1, x0, #32
    rev  w1, w1
    str  w1, [x4]
    rev  w1, w0
    str  w1, [x4, #4]
    ldr  x0, [x10, #0x20]               /* and its size */
    lsr  x1, x0, #32
    rev  w1, w1
    str  w1, [x4, #8]
    rev  w1, w0
    str  w1, [x4, #12]
    mov  x0, #1
    str  x0, [x9, #0x68]
    mov  x30, x19
    ret
mfnone:
    str  xzr, [x9, #0x68]
    mov  x30, x19
    ret

/* ---- MEM_ACCEPT of one piece: x13 handle, x14 address, x15 size; x0 = 0 accepted (host/gunyah_shim.S's).
   Uses x19 for its return. The request is written with the MMU off, straight to memory, and Gunyah reads it through its own cache: its copy
   (hyp/mem/useraccess, copy_from_translated_pa) cleans the lines but does not invalidate them, so a line left there by
   the piece before is read again. The buffer lay across two lines: a new handle with the old piece's address (refused
   NORESOURCE) or size (ARGUMENT_INVALID: 0.3.145's run 2, piece 11, the only one of another size; the Mac's 0.3.86).
   So the buffer has lines of its own, and they are dropped from the caches before and after each write. */
accept:
    mov  x19, x30
    adr  x5, shim_rmbuf
    bl   rmclean
    movz w0, #0x0121
    movk w0, #0x0002, lsl #16
    str  w0, [x5, #0]
    movz w0, #0x0011
    movk w0, #0x5100, lsl #16
    str  w0, [x5, #4]
    str  w13, [x5, #8]
    movz w0, #0x0200
    movk w0, #0x0090, lsl #16
    str  w0, [x5, #12]
    str  wzr, [x5, #16]
    str  wzr, [x5, #20]
    mov  w0, #1
    str  w0, [x5, #24]
    str  w14, [x5, #28]
    lsr  x0, x14, #32
    str  w0, [x5, #32]
    str  w15, [x5, #36]
    lsr  x0, x15, #32
    str  w0, [x5, #40]
    str  wzr, [x5, #44]
    bl   rmclean
    movz x0, #0x801b                    /* MSGQ_SEND */
    movk x0, #0xc600, lsl #16
    mov  x1, x26
    mov  x2, #48
    mov  x3, x5
    mov  x4, #1
    hvc  #0
    str  x0, [x9, #0x10]
    cbnz x0, 9f
    movz x12, #0x0100, lsl #16
1:  adr  x5, shim_rmbuf
    movz x0, #0x801c                    /* MSGQ_RECV */
    movk x0, #0xc600, lsl #16
    mov  x1, x27
    mov  x2, x5
    mov  x3, #240
    hvc  #0
    cbnz x0, 2f
    bl   rmclean
    ldrb w0, [x5, #1]
    and  w0, w0, #3
    cmp  w0, #2                         /* a reply */
    b.ne 2f
    ldr  w0, [x5, #8]                   /* its error code */
    str  x0, [x9, #0x18]
    ret  x19
2:  subs x12, x12, #1
    b.ne 1b
    movn x0, #0
    str  x0, [x9, #0x18]
9:  mov  x0, #1
    ret  x19

/* x5 the buffer: its 256 bytes out of every cache. Keeps all but x7, x8. */
rmclean:
    dsb  sy
    mov  x7, x5
    add  x8, x5, #256
1:  dc   civac, x7
    add  x7, x7, #64
    cmp  x7, x8
    b.lo 1b
    dsb  sy
    ret

/* ---- the resource manager's message queue in the tree at x20: x28 = 1, x26/x27 its capabilities (gunyah_shim.S's). */
rmfind:
    mov  x19, x30
    ldr  w21, [x20, #8]
    rev  w21, w21
    ldr  w22, [x20, #12]
    rev  w22, w22
    add  x23, x20, x21
    add  x24, x20, x22
    mov  x25, #0
    mov  x14, #0
    mov  x28, #0
rmwalk:
    ldr  w0, [x23], #4
    rev  w0, w0
    cmp  w0, #1
    b.eq rmnode
    cmp  w0, #2
    b.eq rmclr
    cmp  w0, #3
    b.eq rmprop
    cmp  w0, #4
    b.eq rmwalk
    b    rmdone
rmnode:
1:  ldrb w1, [x23], #1
    cbnz w1, 1b
    add  x23, x23, #3
    bic  x23, x23, #3
rmclr:
    mov  x25, #0
    mov  x14, #0
    b    rmwalk
rmprop:
    ldr  w1, [x23], #4
    rev  w1, w1
    ldr  w2, [x23], #4
    rev  w2, w2
    add  x3, x24, x2
    mov  x4, x23
    add  x5, x1, #3
    bic  x5, x5, #3
    add  x23, x23, x5
    adr  x6, s_compatible
    bl   streq
    cbz  w0, rmreg
    mov  x3, x4
    add  x16, x4, x1
3:  cmp  x3, x16
    b.hs rmwalk
    adr  x6, s_rm1
    bl   strpre
    cbnz w0, 4f
    adr  x6, s_rm2
    bl   strpre
    cbnz w0, 4f
    adr  x6, s_msgq
    bl   strpre
    cbnz w0, 4f
5:  ldrb w0, [x3], #1
    cbnz w0, 5b
    b    3b
4:  mov  x25, #1
    b    rmcaps
rmreg:
    adr  x6, s_reg
    bl   streq
    cbz  w0, rmwalk
    cmp  w1, #8
    b.ne 6f
    ldr  w17, [x4]
    rev  w17, w17
    ldr  w18, [x4, #4]
    rev  w18, w18
    mov  x14, #1
    b    rmcaps
6:  cmp  w1, #16
    b.lo rmwalk
    ldr  w17, [x4, #4]
    rev  w17, w17
    ldr  w0, [x4]
    rev  w0, w0
    orr  x17, x17, x0, lsl #32
    ldr  w18, [x4, #12]
    rev  w18, w18
    ldr  w0, [x4, #8]
    rev  w0, w0
    orr  x18, x18, x0, lsl #32
    mov  x14, #1
rmcaps:
    cbz  x25, rmwalk
    cbz  x14, rmwalk
    mov  x26, x17
    mov  x27, x18
    mov  x28, #1
    b    rmwalk
rmdone:
    str  x28, [x9, #0x38]
    cbz  x28, 1f
    str  x26, [x9, #0x40]
    str  x27, [x9, #0x48]
1:  mov  x30, x19
    ret

/* ---- every "qcom,gunyah-doorbell" node: doorbell_mask(cap, all, all), doorbell_receive(cap, all) (gunyah_shim.S's).
   Reports: +0x58 the doorbells done, +0x60 the first error. Keeps x26/x27 (the queue) as it found them. */
dbfind:
    mov  x19, x30
    stp  x26, x27, [sp, #-16]!
    ldr  w21, [x20, #8]
    rev  w21, w21
    ldr  w22, [x20, #12]
    rev  w22, w22
    add  x23, x20, x21
    add  x24, x20, x22
    mov  x25, #0
    mov  x14, #0
    mov  x26, #0
    mov  x27, #0
dbwalk:
    ldr  w0, [x23], #4
    rev  w0, w0
    cmp  w0, #1
    b.eq dbnode
    cmp  w0, #2
    b.eq dbend
    cmp  w0, #3
    b.eq dbprop
    cmp  w0, #4
    b.eq dbwalk
    b    dbdone
dbnode:
1:  ldrb w1, [x23], #1
    cbnz w1, 1b
    add  x23, x23, #3
    bic  x23, x23, #3
    mov  x25, #0
    mov  x14, #0
    b    dbwalk
dbend:
    cbz  x25, 2f
    cbz  x14, 2f
    movz x0, #0x8015                    /* doorbell_mask(cap, enable all, ack all) */
    movk x0, #0xc600, lsl #16
    mov  x1, x17
    movn x2, #0
    movn x3, #0
    mov  x4, #0
    hvc  #0
    cbz  x0, 4f
    cbnz x27, 4f
    mov  x27, x0
4:  movz x0, #0x8013                    /* doorbell_receive(cap, all) */
    movk x0, #0xc600, lsl #16
    mov  x1, x17
    movn x2, #0
    mov  x3, #0
    hvc  #0
    add  x26, x26, #1
2:  mov  x25, #0
    mov  x14, #0
    b    dbwalk
dbprop:
    ldr  w1, [x23], #4
    rev  w1, w1
    ldr  w2, [x23], #4
    rev  w2, w2
    add  x3, x24, x2
    mov  x4, x23
    add  x5, x1, #3
    bic  x5, x5, #3
    add  x23, x23, x5
    adr  x6, s_compatible
    bl   streq
    cbz  w0, 5f
    mov  x3, x4
    adr  x6, s_dbl
    bl   streq
    cbz  w0, dbwalk
    mov  x25, #1
    b    dbwalk
5:  adr  x6, s_reg
    bl   streq
    cbz  w0, dbwalk
    cmp  w1, #8
    b.ne dbwalk
    ldr  w17, [x4]
    rev  w17, w17
    ldr  w0, [x4, #4]
    rev  w0, w0
    orr  x17, x0, x17, lsl #32
    mov  x14, #1
    b    dbwalk
dbdone:
    str  x26, [x9, #0x58]
    str  x27, [x9, #0x60]
    ldp  x26, x27, [sp], #16
    mov  x30, x19
    ret

/* x3 a string, x6 a constant: w0 = 1 if equal. */
streq:
    mov  x7, x3
    mov  x8, x6
1:  ldrb w0, [x7], #1
    ldrb w2, [x8], #1
    cmp  w0, w2
    b.ne 2f
    cbnz w0, 1b
    mov  w0, #1
    ret
2:  mov  w0, #0
    ret

/* x3 a string, x6 a constant: w0 = 1 if x3 starts with it; x3 then points past it (memfix reads the next byte). */
strpre:
    mov  x7, x3
    mov  x8, x6
1:  ldrb w2, [x8], #1
    cbz  w2, 2f
    ldrb w0, [x7], #1
    cmp  w0, w2
    b.eq 1b
    mov  w0, #0
    ret
2:  mov  x3, x7
    mov  w0, #1
    ret

s_rm1:        .asciz "gunyah-resource-manager"
s_rm2:        .asciz "qcom,resource-manager"
s_compatible: .asciz "compatible"
s_reg:        .asciz "reg"
s_msgq:       .asciz "qcom,gunyah-message-queue"
s_dbl:        .asciz "qcom,gunyah-doorbell"
s_memory:     .asciz "memory"

    .balign 8
hv_droidvm_shim_params:
    .quad 0                             /* the hand-over page (droidvm.c fills these in) */
    .quad 0                             /* the device tree */
    .quad 0                             /* the firmware's entry */
    .balign 64
shim_rmbuf:
    .fill 256, 1, 0

    .balign 2048
shim_vectors:
    .rept 16
    adr  x1, hv_droidvm_shim_params
    ldr  x10, [x1]
    add  x9, x10, #0x4000
    mrs  x1, esr_el1
    str  x1, [x9, #0x20]
    mrs  x1, elr_el1
    str  x1, [x9, #0x28]
    mrs  x1, far_el1
    str  x1, [x9, #0x30]
    b    stop
    .balign 128
    .endr
    .balign 16
    .fill 4096, 1, 0                    /* the stack dbfind saves two registers on */
shim_stack_top:
hv_droidvm_shim_end:

/*
 * Microsoft x64 calling convention for GS cooperative threads.
 * Both sides run on the same OS thread. The GS stack is committed in
 * guest memory so translated code can continue to address local values.
 */

    .text
    .globl orre_gs_swap
    .p2align 4
    .seh_proc orre_gs_swap
orre_gs_swap:
    pushq %rbp
    .seh_pushreg %rbp
    pushq %rbx
    .seh_pushreg %rbx
    pushq %rdi
    .seh_pushreg %rdi
    pushq %rsi
    .seh_pushreg %rsi
    pushq %r12
    .seh_pushreg %r12
    pushq %r13
    .seh_pushreg %r13
    pushq %r14
    .seh_pushreg %r14
    pushq %r15
    .seh_pushreg %r15
    subq $168, %rsp
    .seh_stackalloc 168
    .irp reg,6,7,8,9,10,11,12,13,14,15
    movaps %xmm\reg, 16*(\reg-6)(%rsp)
    .seh_savexmm %xmm\reg, 16*(\reg-6)
    .endr
    stmxcsr 160(%rsp)
    fnstcw 164(%rsp)
    .seh_endprologue

    /* NT_TIB.StackBase and StackLimit describe the active stack. */
    movq %gs:8, %r8
    movq %gs:16, %r9
    movq %rsp, 0(%rcx)
    movq %r8, 8(%rcx)
    movq %r9, 16(%rcx)
    movq 8(%rdx), %r8
    movq 16(%rdx), %r9
    movq %r8, %gs:8
    movq %r9, %gs:16
    movq 0(%rdx), %rsp

    ldmxcsr 160(%rsp)
    fldcw 164(%rsp)
    .irp reg,6,7,8,9,10,11,12,13,14,15
    movaps 16*(\reg-6)(%rsp), %xmm\reg
    .endr
    addq $168, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rsi
    popq %rdi
    popq %rbx
    popq %rbp
    retq
    .seh_endproc

    .globl orre_gs_context_init
    .p2align 4
orre_gs_context_init:
    /* RCX = context, RDX = low stack limit, R8 = stack top,
       R9 = entry, and the fifth argument is the thread. */
    leaq -256(%r8), %rax
    movq %rax, 0(%rcx)
    movq %r8, 8(%rcx)
    movq %rdx, 16(%rcx)
    xorps %xmm0, %xmm0
    .irp off,0,16,32,48,64,80,96,112,128,144,160,176,192,208,224,240
    movaps %xmm0, \off(%rax)
    .endr
    stmxcsr 160(%rax)
    fnstcw 164(%rax)
    movq 40(%rsp), %r10
    movq %r10, 192(%rax)  /* r12 */
    movq %r9, 216(%rax)   /* rbx */
    leaq .Lgs_context_start(%rip), %r10
    movq %r10, 232(%rax)  /* first return from orre_gs_swap */
    retq

    .p2align 4
    .seh_proc .Lgs_context_start
.Lgs_context_start:
    /* Synthetic entry RSP is 16-byte aligned and has a zero return
       address. Reserve the callee's 32-byte home area. */
    subq $32, %rsp
    .seh_stackalloc 32
    .seh_endprologue
    movq %r12, %rcx
    callq *%rbx
    ud2
    .seh_endproc

    .globl orre_gs_call_words
    .p2align 4
    .seh_proc orre_gs_call_words
orre_gs_call_words:
    /* Home area, four stack arguments, and call alignment. */
    subq $72, %rsp
    .seh_stackalloc 72
    .seh_endprologue
    movq %rcx, %r11
    movq %rdx, %r10
    .irp off,32,40,48,56
    movq \off(%r10), %rax
    movq %rax, \off(%rsp)
    .endr
    movq 0(%r10), %rcx
    movq 8(%r10), %rdx
    movq 16(%r10), %r8
    movq 24(%r10), %r9
    callq *%r11
    addq $72, %rsp
    retq
    .seh_endproc

/* Microsoft x64 ABI。例外の伝播はスタック切替をまたいでサポートしない。 */
#if defined(ORRE_WINDOWS_RUNTIME) && defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
.text
.p2align 4
.globl orre_win64_enter_stack
.seh_proc orre_win64_enter_stack
orre_win64_enter_stack:
    pushq %rbx
    .seh_pushreg %rbx
    pushq %rbp
    .seh_pushreg %rbp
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
    subq $200, %rsp
    .seh_stackalloc 200
    movaps %xmm6, 0(%rsp)
    .seh_savexmm %xmm6, 0
    movaps %xmm7, 16(%rsp)
    .seh_savexmm %xmm7, 16
    movaps %xmm8, 32(%rsp)
    .seh_savexmm %xmm8, 32
    movaps %xmm9, 48(%rsp)
    .seh_savexmm %xmm9, 48
    movaps %xmm10, 64(%rsp)
    .seh_savexmm %xmm10, 64
    movaps %xmm11, 80(%rsp)
    .seh_savexmm %xmm11, 80
    movaps %xmm12, 96(%rsp)
    .seh_savexmm %xmm12, 96
    movaps %xmm13, 112(%rsp)
    .seh_savexmm %xmm13, 112
    movaps %xmm14, 128(%rsp)
    .seh_savexmm %xmm14, 128
    movaps %xmm15, 144(%rsp)
    .seh_savexmm %xmm15, 144
    movq %rsp, %r12
    .seh_setframe %r12, 0
    .seh_endprologue

    stmxcsr 160(%rsp)
    fnstcw 164(%rsp)
    movq %rsp, 0(%rcx)
    movq 8(%rcx), %r10
    movq %r10, 168(%rsp)
    movq 8(%r10), %rax
    movq %rax, 176(%rsp)
    movq 16(%r10), %rax
    movq %rax, 184(%rsp)
    movq 24(%rcx), %rax
    movq 16(%rcx), %r11
    movq %rax, 16(%r10)
    movq %r11, 8(%r10)

    /* CALLの直前は16バイト境界。引数のホーム領域を32バイト確保する。 */
    leaq -32(%r11), %rsp
    movq %r8, %rcx
    callq *%rdx
    movq %r12, %rsp
.Lrestore_host:
    movq 168(%rsp), %r10
    movq 176(%rsp), %r11
    movq %r11, 8(%r10)
    movq 184(%rsp), %r11
    movq %r11, 16(%r10)
    ldmxcsr 160(%rsp)
    fldcw 164(%rsp)
    movaps 0(%rsp), %xmm6
    movaps 16(%rsp), %xmm7
    movaps 32(%rsp), %xmm8
    movaps 48(%rsp), %xmm9
    movaps 64(%rsp), %xmm10
    movaps 80(%rsp), %xmm11
    movaps 96(%rsp), %xmm12
    movaps 112(%rsp), %xmm13
    movaps 128(%rsp), %xmm14
    movaps 144(%rsp), %xmm15
    addq $200, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rsi
    popq %rdi
    popq %rbp
    popq %rbx
    retq
.seh_endproc

.p2align 4
.globl orre_win64_leave_stack
orre_win64_leave_stack:
    /* 所有するワーカーの終了専用。戻り値をNULLにしてホストに戻す。 */
    movq %rcx, %rsp
    xorl %eax, %eax
    jmp .Lrestore_host
#endif

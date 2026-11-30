/* 自作のApple ARM64 ABI用ブリッジ。実行コードはビルド時に静的リンクする。 */
.text
.p2align 2
.globl _orre_call_guest_stack
_orre_call_guest_stack:
    stp x29, x30, [sp, #-32]!
    stp x19, x20, [sp, #16]
    mov x29, sp
    mov x19, sp
    mov x20, x1
    mov sp, x0
    mov x0, x2
    blr x20
    mov sp, x19
    ldp x19, x20, [sp, #16]
    ldp x29, x30, [sp], #32
    ret

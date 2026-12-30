; Start of a program that uses the C library.
bits 64
global _start
extern __yos_start
section .text._start
_start:
    xor rbp, rbp
    and rsp, -16
    call __yos_start
.hang:
    jmp .hang

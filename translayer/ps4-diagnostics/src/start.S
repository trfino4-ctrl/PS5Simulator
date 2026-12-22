/* Payload Guest jumps to the first byte of this raw payload. */
.section .text.startup,"ax",@progbits
.global _start
.extern main
_start:
    jmp main

@ Start-up code of the GBA build: header, stacks, memory, main().
    .section .crt0, "ax"
    .arm
    .global _start
_start:
    b   start
    .space 156                  @ logo: filled in only for real hardware, never committed
    .ascii "SMAS SMW"
    .space 4
    .ascii "TEST00"
    .byte 0x96
    .space 13
start:
    mov r0, #0x12               @ interrupt mode stack
    msr cpsr_c, r0
    ldr sp, =0x03007fa0
    mov r0, #0x1f               @ system mode stack
    msr cpsr_c, r0
    ldr sp, =0x03007f00
    ldr r0, =0x04000204         @ fastest usual cartridge timing, prefetch on
    ldr r1, =0x4317
    strh r1, [r0]
    ldr r0, =__iwram_load       @ initialised data and fast code
    ldr r1, =__iwram_start
    ldr r2, =__iwram_end
1:  cmp r1, r2
    ldrlo r3, [r0], #4
    strlo r3, [r1], #4
    blo 1b
    ldr r1, =__bss_start
    ldr r2, =__bss_end
    mov r3, #0
2:  cmp r1, r2
    strlo r3, [r1], #4
    blo 2b
    ldr r0, =main
    mov lr, pc
    bx  r0
3:  b   3b

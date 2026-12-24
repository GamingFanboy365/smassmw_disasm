@ Start-up code of the GBA build: header, registers, stacks, memory, main().
@ A flash cart's menu may have run before, so nothing is taken for granted here.
    .section .crt0, "ax"
    .arm
    .global _start
_start:
    b   start
    .space 156                  @ boot logo and, below, the checksum: tools/port/gba.py fills them in
    .ascii "SMAS SMW"
    .space 4
    .ascii "TEST00"
    .byte 0x96
    .space 13
start:
    mov r4, #0x04000000
    mov r0, #0
    str r0, [r4, #0x208]        @ interrupts off
    add r1, r4, #0x200
    strh r0, [r1]
    strh r0, [r4, #0xba]        @ the four DMA channels
    strh r0, [r4, #0xc6]
    strh r0, [r4, #0xd2]
    strh r0, [r4, #0xde]
    str r0, [r4, #0x100]        @ timers
    str r0, [r4, #0x104]
    str r0, [r4, #0x108]
    str r0, [r4, #0x10c]
    add r2, r4, #0x58
    mov r1, r4                  @ picture registers: everything off
1:  str r0, [r1], #4
    cmp r1, r2
    blo 1b
    strh r0, [r4, #0x84]        @ sound off
    add r1, r4, #0x200          @ slow cartridge timing until cart_speed() has tested the fast one
    mov r0, #3
    strh r0, [r1, #4]

    mov r0, #0x12               @ interrupt mode stack
    msr cpsr_c, r0
    ldr sp, =0x03007fa0
    mov r0, #0x1f               @ system mode stack
    msr cpsr_c, r0
    ldr sp, =__stack_top

    mov r1, #0x05000000         @ colours first: a black screen
    add r2, r1, #0x400
    bl  clear
    ldr r1, =__iwram_start      @ initialised data and fast code
    ldr r2, =__iwram_end
    ldr r0, =__iwram_load
2:  cmp r1, r2
    ldrlo r3, [r0], #4
    strlo r3, [r1], #4
    blo 2b
    ldr r1, =__bss_start
    ldr r2, =__bss_end
    bl  clear
    ldr r1, =__ewram_start
    ldr r2, =__ewram_end
    bl  clear
    mov r1, #0x06000000         @ video memory
    add r2, r1, #0x18000
    bl  clear
    mov r1, #0x07000000         @ sprites
    add r2, r1, #0x400
    bl  clear
    ldr r0, =main
    mov lr, pc
    bx  r0
3:  b   3b

clear:                          @ from r1 to r2, in whole words
    mov r3, #0
    mov r4, #0
    mov r5, #0
    mov r6, #0
    sub r7, r2, #16
4:  cmp r1, r7
    stmlsia r1!, {r3-r6}
    bls 4b
5:  cmp r1, r2
    strlo r3, [r1], #4
    blo 5b
    bx  lr

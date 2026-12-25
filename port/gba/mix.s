@ The parts of the sound that run most, in fast memory; the PC versions in mixer.c say what they do.
@ Also the interrupt routine.
    .section .iwram, "ax", %progbits
    .arm
    .balign 4

@ void mix_voice(s32 *to, u32 groups, Channel *c, s32 louder)
    .global mix_voice
    .type mix_voice, %function
mix_voice:
    stmfd sp!, {r4-r11, lr}
    ldmia r2, {r4-r7}           @ sample, place in it (14 bits of fraction), step, volume
1:  ldmia r0, {r8-r11}
    add r7, r7, r3
    mov r12, r5, lsr #14
    ldrsb r12, [r4, r12]
    add r5, r5, r6
    mov lr, r5, lsr #14
    mla r8, r7, r12, r8
    ldrsb lr, [r4, lr]
    add r5, r5, r6
    mov r12, r5, lsr #14
    mla r9, r7, lr, r9
    ldrsb r12, [r4, r12]
    add r5, r5, r6
    mov lr, r5, lsr #14
    mla r10, r7, r12, r10
    ldrsb lr, [r4, lr]
    add r5, r5, r6
    subs r1, r1, #1
    mla r11, r7, lr, r11
    stmia r0!, {r8-r11}
    bne 1b
    add r4, r4, r5, lsr #14
    mov r5, r5, lsl #18
    mov r5, r5, lsr #18
    stmia r2, {r4-r7}
    ldmfd sp!, {r4-r11, lr}
    bx lr

@ void mix_echo(s32 *with, s16 *from, u32 pairs, u32 feedback, u32 volume)
    .global mix_echo
    .type mix_echo, %function
mix_echo:
    stmfd sp!, {r4-r8, lr}
    ldr r4, [sp, #24]
1:  ldrsh r5, [r1]
    ldmia r0, {r6, r7}
    mla r8, r3, r5, r6          @ to be repeated
    add r8, r8, r7
    mul lr, r5, r4              @ to be heard
    add r6, r6, lr
    add r7, r7, lr
    stmia r0!, {r6, r7}
    mov r8, r8, asr #9
    mov r5, r8, asr #15
    cmp r5, r8, asr #31         @ more than 16 bits?
    movne r5, r8, asr #31
    eorne r8, r5, #0x7f00
    eorne r8, r8, #0xff
    strh r8, [r1], #2
    subs r2, r2, #1
    bne 1b
    ldmfd sp!, {r4-r8, lr}
    bx lr

@ void mix_clear(s32 *to, u32 groups)
    .global mix_clear
    .type mix_clear, %function
mix_clear:
    stmfd sp!, {r4, lr}
    mov r2, #0
    mov r3, #0
    mov r4, #0
    mov r12, #0
1:  stmia r0!, {r2-r4, r12}
    subs r1, r1, #1
    bne 1b
    ldmfd sp!, {r4, lr}
    bx lr

@ s32 mix_out(s8 *to, const s32 *from, u32 groups, s32 rest)
    .global mix_out
    .type mix_out, %function
mix_out:
    stmfd sp!, {r4-r5, lr}
    mov r2, r2, lsl #2
1:  ldr r4, [r1], #4
    add r4, r4, r3
    mov r12, r4, asr #14
    sub r3, r4, r12, lsl #14
    cmp r12, #127
    movgt r12, #127
    cmn r12, #128
    mvnlt r12, #127
    strb r12, [r0], #1
    subs r2, r2, #1
    bne 1b
    mov r0, r3
    ldmfd sp!, {r4-r5, lr}
    bx lr

@ void *memcpy(void *to, const void *from, size_t bytes), instead of the C library's, which is in the cartridge
    .global memcpy
    .type memcpy, %function
memcpy:
    stmfd sp!, {r0, r4-r10, lr}
    orr r3, r0, r1
    tst r3, #3
    bne 3f
    subs r2, r2, #32
    blo 2f
1:  ldmia r1!, {r3-r10}
    subs r2, r2, #32
    stmia r0!, {r3-r10}
    bhs 1b
2:  add r2, r2, #32
4:  subs r2, r2, #4
    ldrhs r3, [r1], #4
    strhs r3, [r0], #4
    bhi 4b
    addlo r2, r2, #4
3:  subs r2, r2, #1
    ldrhsb r3, [r1], #1
    strhsb r3, [r0], #1
    bhi 3b
    ldmfd sp!, {r0, r4-r10, lr}
    bx lr

@ The BIOS calls this for each interrupt, with r0-r3 and r12 saved and a small stack of its own.
    .global interrupt
    .type interrupt, %function
interrupt:
    mov r0, #0x04000000
    ldr r1, [r0, #0x200]        @ wanted; and what has happened
    and r1, r1, r1, lsr #16
    add r0, r0, #0x200
    strh r1, [r0, #2]           @ seen, for the hardware and for the BIOS
    mov r2, #0x03000000
    add r2, r2, #0x8000
    ldrh r3, [r2, #-8]
    orr r3, r3, r1
    strh r3, [r2, #-8]
    tst r1, #1                  @ the vertical blank: must not wait
    beq 1f
    stmfd sp!, {r1, lr}
    bl on_blank
    ldr r2, =picture_waits
    ldr r2, [r2]
    cmp r2, #0
    beq 2f
    mov r2, #0x9f               @ a picture is ready: on the game's stack, with no more interrupts
    msr cpsr_c, r2
    stmfd sp!, {r2, lr}
    ldr r0, =hand_over
    mov lr, pc
    bx r0
    ldmfd sp!, {r2, lr}
    mov r2, #0x92
    msr cpsr_c, r2
2:  ldmfd sp!, {r1, lr}
1:  tst r1, #4                  @ a line of the picture
    bxeq lr
    stmfd sp!, {r1, lr}
    bl on_line
    ldmfd sp!, {r1, lr}
    cmp r0, #0                  @ time to make sound?  That takes long, so
    bxeq lr                     @ all this may interrupt it, and it uses the game's stack.
    mrs r2, spsr
    stmfd sp!, {r2, lr}
    mov r2, #0x1f
    msr cpsr_c, r2
    stmfd sp!, {r2, lr}
    ldr r0, =sound_line
    mov lr, pc
    bx r0
    ldmfd sp!, {r2, lr}
    mov r2, #0x92
    msr cpsr_c, r2
    ldmfd sp!, {r2, lr}
    msr spsr_cxsf, r2
    bx lr
    .ltorg

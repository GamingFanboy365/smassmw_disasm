/* The GBA's sound hardware.  A timer takes a sample from the sound chip's buffer every 924 cycles, and whenever 16 bytes
 * of it are free, DMA channel 2 brings them.  A picture takes 280896 cycles, which is exactly 304 samples, so the DMA can
 * start again with the next part in each vertical blank; no part is too short or too long.  See docs/gba-hardware.md. */
#include "video.h"
#include "sound.h"

enum { MIX_AT = 2 };                    /* line: when the vertical blank's work is over */

COLD void sound_start(void)
{
    REG16(0x84) = 0x80;                 /* the sound hardware on, before the rest */
    REG16(0x80) = 0;                    /* the four old channels: off */
    REG16(0x88) = 0x200;                /* as the BIOS sets it */
    REG16(0x82) = (u16)0xb008;          /* channel B: full volume, left and right, timer 0, buffer empty */
    while (REG16(6) != 166) ;           /* so the 16 bytes are never brought near the vertical blank */
    sound_blank();
    REG16(0x100) = (u16)-924;
    REG16(0x102) = 0x80;
    REG16(4) = (u16)(0x28 | MIX_AT << 8);       /* interrupts: vertical blank, this line */
    REG16(0x200) = 5;
}

/* In each vertical blank. */
void sound_blank(void)
{
    REG16(0xd2) = 0;
    REG32(0xc8) = (u32)mixer_heard();
    REG32(0xcc) = 0x040000a4;           /* channel B: VisualBoyAdvance only knows DMA 1 with A and DMA 2 with B */
    REG32(0xd0) = 0xb6400004;           /* on, when the sound chip asks, 32 bits, again and again, always to that address */
}

/* In line MIX_AT of each picture. */
void sound_line(void)
{
    static volatile u8 running;
    if (running) return;                /* it took more than a whole picture? */
    running = 1;
    mix_picture();
    running = 0;
}

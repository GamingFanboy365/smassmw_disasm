/* For the vertical blank of the games: what goes to the video chip and the sound program while no line is drawn (shell.c). */
#ifndef PORT_UPLOADS_H
#define PORT_UPLOADS_H
#include "../core/snes.h"

enum { NEXT = 0x80, NEXT_ROW = 0x81 };          /* where the word after this one goes, for $2115 */

/* Memory by its address in the console, for the places that the games copy from. */
static inline const u8 *source(u32 bank, u32 a)
{
    if ((bank & 0xfe) == 0x7e) return wram + ((bank & 1) << 16 | a);
    return a & 0x8000 ? cart_rom + ((bank << 15 & 0x3f8000) | (a & 0x7fff)) : wram + a;
}

/* Registers that only keep their value, and those that take two bytes, one after the other. */
static inline void keep(u32 n, u32 v) { if (ppu.reg[n] != v) ppu_write(n, v); }
static inline void write_twice(u32 n, u32 v) { ppu_write(n, v & 255); ppu_write(n, v >> 8 & 255); }

/* These copy at once and take no time. */
void chip_tiles(u32 step, u32 to, const u8 *from, u32 bytes);
void chip_colours(u32 from);                    /* all 256, from work RAM */
void chip_sprites(u32 from);                    /* all 128 with their extra bits */

/* A gamepad's two bytes, which player `player` uses. */
static inline u32 pad_of(u32 player)
{
    u32 port = 0x4218 + sram[player ? 0x1FF6 : 0x1FF4];
    u32 second = mem_read(port);
    return second | mem_read(port + 1) << 8;
}

/* The interrupts of each game, for shell.c: the vertical blank, and a line of the picture.  They return 0, with nothing
 * changed, if the original has to do it. */
int smb1_blank(Cpu *c, int second_game);
int smb1_line(Cpu *c);
int smb3_line(Cpu *c);
int smw_blank(Cpu *c);
int smw_line(Cpu *c);

/* Gives the sound program the orders in the four bytes at `at` in work RAM.  What it got is noted at + 4, an order that was
 * not answered yet is counted at + 10. */
void send_sounds(u32 at);
#endif

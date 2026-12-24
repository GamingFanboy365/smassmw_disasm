/* The cartridge: how fast it can be read, and the saved games.  Runs in the fast work RAM. */
#include "video.h"

#define WAITCNT REG16(0x204)
enum { SLOW = 0x0003, FAST = 0x4317, WORDS = 0x20000 };
#define SAVE_CHIP ((volatile u8 *)0x0e000000)

/* Loaders look for this text to find out what kind of save chip a game needs. */
const char save_type[] __attribute__((aligned(4), used, section(".save_type"))) = "SRAM_V113";

static u32 checksum(void)               /* of the first 512 KB */
{
    const volatile u32 *p = (const volatile u32 *)0x08000000;
    u32 sum = 0;
    for (u32 k = 0; k < WORDS; k++) sum = (sum << 1 | sum >> 31) + p[k];
    return sum;
}

/* Some flash carts can't be read as fast as a normal game is.  So compare what comes at both speeds.
 * Holding Select while switching on keeps the slow one. */
void cart_speed(void)
{
    u32 right;
    WAITCNT = SLOW;
    if (!(REG16(0x130) & 4)) return;
    right = checksum();
    WAITCNT = FAST;
    for (int k = 0; k < 3; k++)
#ifdef TEST_SLOW_CART                   /* for tests: behave as on a cart that is too slow */
        if (checksum() != right + 1) { WAITCNT = SLOW; return; }
#else
        if (checksum() != right) { WAITCNT = SLOW; return; }
#endif
}

/* The game works on a copy in work RAM, because the chip can only be read and written byte by byte.  What the game has just
 * written goes to the chip first, so that a file is safe within a few frames: up to 256 bytes per frame.  And one after
 * another all other pieces are compared, too; one round takes about two seconds. */
enum { PIECE = 64, PIECES = sizeof sram / PIECE, AT_ONCE = 4 };

COLD void save_load(void)
{
    for (u32 k = 0; k < sizeof sram; k++) sram[k] = SAVE_CHIP[k];
}

__attribute__((noinline)) static void save_piece(u32 n)
{
    for (u32 a = n * PIECE; a < (n + 1) * PIECE; a++) if (SAVE_CHIP[a] != sram[a]) SAVE_CHIP[a] = sram[a];
}

COLD void save_step(void)
{
    static u32 at;
    u32 left = AT_ONCE;
    for (u32 w = 0; w < PIECES / 32; w++) for (u32 bit = 0; sram_new[w] && left && bit < 32; bit++)
        if (sram_new[w] >> bit & 1) {
            sram_new[w] ^= 1u << bit;
            save_piece(w * 32 + bit);
            left--;
        }
    if (left) save_piece(at++ % PIECES);
}

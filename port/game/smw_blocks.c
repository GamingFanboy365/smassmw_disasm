/* Super Mario World: the level's blocks. */
#include "smw.h"

/* While a P-switch counts down, coins are blocks and blocks are coins.  high: the block number's high byte,
 * the low one is in block_low.  Returns the high byte that counts: not 0 for solid blocks. */
u32 smw_switch_block(u32 high)
{
    enum { DOOR = 0x29, COIN = 0x2B, USED_BLOCK = 0x32, MUNCHER = 0x2F };
    u32 low = block_low;
    if (!high) {
        if (low == DOOR) {
            last_y = coin_switch_time;
            return last_y ? block_low = 0x24 : 0;
        }
        last_y = low;
        if (low == COIN) {
            last_y = coin_switch_time;
            if (!last_y) return 0;
        } else {                                /* blocks that Yoshi's colours or switches fill */
            low = (low - 0xEC) & 0xff;
            if (low >= 0x10) return 0;
            V(0x1423) = (u8)(low + 1);
        }
        return block_low = USED_BLOCK;
    }
    last_y = low == USED_BLOCK ? coin_switch_time : low == MUNCHER ? silver_switch_time : 0;
    if (!last_y) { if (low != USED_BLOCK && low != MUNCHER) last_y = low; return high; }
    block_low = last_y = COIN;
    return 0;
}

/* The block at block_x, block_y: number in block_low and the result.  $8E: which layer (bit 7) and whether it is
 * a vertical one. */
u32 smw_block_at_point(void)
{
    u32 x = block_x, y = block_y, second = V(0x8E) >> 7, at;
    int up = second ? (V(0x8E) & 0x7F) != 0 : V(0x8E) != 0;
    V(0x1423) = 0;
    if (!up) {
        if (y >= 0x1B0) return 0x100;
        scratch(0) = y & 0xF0;
        if (x >> 8 >= (second ? 0x10 : level_screens)) return 0x100;
        at = second ? TABLE(Map16ScreenLoH2)[x >> 8] | TABLE(Map16ScreenHiH2)[x >> 8] << 8
                    : TABLE(Map16ScreenLoH)[x >> 8] | TABLE(Map16ScreenHiH)[x >> 8] << 8;
        at += y & 0xff00;
    } else {
        if (x >> 8 >= 2 || y >> 8 >= (second ? 0x0E : level_screens)) return 0x100;
        at = second ? TABLE(Map16ScreenLoV2)[y >> 8] | TABLE(Map16ScreenHiV2)[y >> 8] << 8
                    : TABLE(Map16ScreenLoV)[y >> 8] | TABLE(Map16ScreenHiV)[y >> 8] << 8;
        at += x & 0xff00;
    }
    at = (at + ((y & 0xF0) | (x >> 4 & 15))) & 0xffff;
    set_word(0x00, at);
    scratch(2) = 0x7F;
    block_low = wram[at];
    return smw_switch_block(wram[0x10000 | at]);
}

/* ================================================================ glue */
ROUTINE(SMW_RemapMap16ForPSwitch, RTL, 257)
{
    set_a(c, smw_switch_block(reg_a(c)));
    set_nz(c, reg_a(c));
    return DONE;
}

ROUTINE(SMW_GetMap16TileAtPoint, RTS, 1300)
{
    u32 high = smw_block_at_point();
    c->mx |= 2;
    set_a(c, high & 0xff);                      /* $100: outside of the level */
    c->Y = high == 0x100 ? 0x25 : block_low;
    set_nz(c, reg_a(c));
    return DONE;
}

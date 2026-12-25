/* How the GBA shows what the console's registers ask for: which layer is in front of which, windows, mixed colours.
 * A picture has only a few different sets of these registers, so this is worked out once for each set
 * and not for every line.  It can stay in the cartridge.
 *
 * The console's "sub screen": where the backdrop or a layer chosen in $2131 is what the main screen shows, the picture
 * behind it on the sub screen is added.  Mostly the backdrop is chosen and black.  Then layers on the
 * sub screen are the same as layers behind everything else. */
#include <string.h>
#include "video.h"

Plan plans[SETS] __attribute__((section(".ewram")));
int plan_faults;
struct Layers layers = {{0, 1, 3}, {9, 9, 9}, {0, 1, 3, 2}, {0, 1, 3, 2}, 0, 0};

/* What a screen is made of: the tiles of each layer with and without priority, and sprites 0 to 3. */
enum { A1, A0, B1, B0, C1, C0, S0, S1, S2, S3, END };
/* From front to back in modes 1, 1 with BG3 in front, and 2. */
static const u8 order1[] = {S3, A1, B1, S2, A0, B0, S1, C1, S0, C0, END};
static const u8 order1_front[] = {C1, S3, A1, B1, S2, A0, B0, S1, S0, C0, END};
static const u8 order2[] = {S3, A1, S2, B1, S1, A0, S0, B0, END};

static const u8 order7[] = {S3, S2, S1, A0, S0, END};

static const u8 *mode_order(const RegSet *r)
{
    return (r->mode & 7) == 7 ? order7 : (r->mode & 7) == 2 ? order2 : r->mode & 8 ? order1_front : order1;
}

static u32 mode_layers(const RegSet *r) { return (r->mode & 7) == 2 ? 3 : (r->mode & 7) == 7 ? 1 : 7; }

/* Layers that show only as light on the backdrop. */
static u32 only_sub(const RegSet *r)
{
    return (r->select & 2) && (r->math & 0x20) ? r->sub & ~r->main : 0;
}

/* Gives everything a set shows one of the GBA's four priorities, 0 in front.  Where they are equal, the GBA has sprites
 * in front, then the layer with the lower number.  The sprites have theirs already if not sprites_too.  Returns how many
 * more priorities would be needed, and how many of the sprites are in front of something wrong. */
static int find_depths(const RegSet *r, u32 present, const u8 *back, const u8 *front, u8 *depth, int sprites_too)
{
    int now = 0, top = -1, wrong = 0;
    u32 behind = only_sub(r) & 31, in7 = (r->mode & 7) == 7;
    if (in7) present |= 1u << A0;
    for (int pass = 0; pass < 2; pass++) {
        u32 on = pass ? behind : r->main;
        for (const u8 *o = mode_order(r); *o != END; o++) {
            if (!(present >> *o & 1) || !(on >> (*o >= S0 ? 4 : *o / 2) & 1)) continue;
            if (*o >= S0) {
                if (!sprites_too) {
                    wrong += depth[*o] < now + (top >= 0);
                    if (depth[*o] > now) { now = depth[*o]; top = -1; }
                    continue;
                }
                if (top >= 0) { now++; top = -1; }
            } else {
                int n = *o & 1 || front[*o / 2] > 3 ? back[*o / 2] : front[*o / 2];
                if (in7) n = 2;
                if (n < top) { now++; top = -1; }
                if (n > top) top = n;
            }
            depth[*o] = (u8)(now > 3 ? 3 : now);
        }
    }
    return wrong + (now > 3 ? now - 3 : 0);
}

/* Whether a window setting (as in $2123) covers a place in window 1 or 2. */
static u32 covered(u32 use, u32 logic, u32 w1, u32 w2)
{
    w1 ^= use & 1;
    w2 ^= use >> 2 & 1;
    if (!(use & 8)) return use & 2 ? w1 : 0;
    if (!(use & 2)) return w2;
    return logic == 0 ? w1 | w2 : logic == 1 ? w1 & w2 : logic == 2 ? w1 ^ w2 : !(w1 ^ w2);
}

/* The main screen's layers that are mixed with the sub screen. */
static u32 mixed_layers(const RegSet *r) { return r->select & 2 && !(r->math & 0x80) ? r->main & r->math & 31 : 0; }

/* Whether window 1 leaves out a part of the screen in one of the lines with this set. */
int window_closes(u32 set)
{
    for (u32 k = 0; ; k++) {
        const LineRegs *l = &kept[k];
        if (l->set == set && (l->left > view.left || l->right < view.left + COLUMNS - 1)) return 1;
        if (kept_from[k + 1] >= 224) return 0;
    }
}

/* The brightest part's.  But a darker part in which layers are mixed can't get its brightness in another way. */
COLD u32 picture_light(void)
{
    u32 most = 0, mixed = 0;
    for (u32 k = 0; k < num_sets; k++) {
        const RegSet *r = &reg_sets[k];
        if (r->mode & 0x80) continue;
        if (r->bright > most) most = r->bright;
        if (r->bright > mixed && mixed_layers(r) && !window_closes(k)) mixed = r->bright;
    }
    return mixed ? mixed : most;
}

/* BG3 at half its brightness, with a fixed colour that water() in mode1.c has to correct. */
int is_water(const RegSet *r)
{
    if ((r->math & 0xe4) != 0x64 || !(mixed_layers(r) & 4) || (only_sub(r) & 31)) return 0;
    for (u32 k = 0; ; k++) {
        if (kept[k].set == r - reg_sets && kept[k].fixed) return 1;
        if (kept_from[k + 1] >= 224) return 0;
    }
}

/* A grey fixed colour that is added to whole layers, but only inside or outside of windows: the light
 * of the lamps in the ending of Super Mario Bros. 3.  The GBA can only make a part of the picture brighter, which
 * is nearly the same for dark colours.  Returns how much, in 16ths; 0: there is no such thing. */
COLD u32 lamp(const RegSet *r)
{
    u32 region = r->select >> 4 & 3;
    if (!r->windows[2] || (region != 1 && region != 2) || r->select & 2 || r->math & 0xc0 || !(r->math & r->main & 15)) return 0;
    for (u32 k = 0; ; k++) {
        u32 grey = kept[k].fixed & 31;
        if (kept[k].set == r - reg_sets && grey) return kept[k].fixed == grey * 0x421 ? (grey * 16 + 15) / 31 : 0;
        if (kept_from[k + 1] >= 224) return 0;
    }
}

/* Whether window 1 is inside window 2 wherever both are there. */
static u32 window_in_window(u32 set)
{
    u32 found = 0;
    for (u32 k = 0; ; k++) {
        const LineRegs *l = &kept[k];
        if (l->set == set && l->left <= l->right && l->left2 <= l->right2) {
            if (l->left < l->left2 || l->right > l->right2) return 0;
            found = 1;
        }
        if (kept_from[k + 1] >= 224) return found;
    }
}

/* The fixed colour is so dark that nobody misses it. */
COLD int nearly_black(u32 set)
{
    enum { DARK = 4 };
    for (u32 k = 0; ; k++) {
        u32 c = kept[k].fixed;
        if (kept[k].set == set && ((c & 31) > DARK || (c >> 5 & 31) > DARK || (c >> 10 & 31) > DARK)) return 0;
        if (kept_from[k + 1] >= 224) return 1;
    }
}

/* A window closes over mixed layers.  The GBA can either mix them or give the backdrop the fixed colour inside the
 * window only.  Rather the layers, if hardly any of the backdrop is seen: it is dark, or behind water or a background
 * at half its brightness. */
COLD int layers_before_circle(u32 set)
{
    const RegSet *r = &reg_sets[set];
    return nearly_black(set) || ((r->math & 0x60) == 0x60 && (only_sub(r) & 31)) || (is_water(r) && mostly_water());
}

static u32 on_screen;           /* the layers that aren't empty in this view, and the sprites */

static void make_plan(Plan *p, const RegSet *r)
{
    static const u8 region[4] = {0, 1, 2, 3};   /* never, outside, inside, always */
    u32 behind = only_sub(r) & 31, shown = r->main | r->sub, on_gba[5], half = r->math & 0x40;
    for (int k = 0; k < 5; k++)
        on_gba[k] = k == 4 ? 16 : k == 3 || !(mode_layers(r) >> k & 1) ? 0
            : (r->mode & 7) == 7 ? 4 : (1u << layers.back[k] | (layers.front[k] < 4 ? 1u << layers.front[k] : 0));
    u32 inner = window_in_window((u32)(r - reg_sets)), light = lamp(r);
    p->adds = 0;
    p->unused = r->mode >> 7;
    for (int place = 0; place < 3; place++) {
        u32 w1 = place == 0, w2 = place == 1 || (w1 && inner), bits = 0;
        u32 inside = covered(r->windows[2] >> 4, r->logic[1] >> 2 & 3, w1, w2);
        u32 skip = region[r->select >> 4 & 3] >> !!inside & 1;
        for (int k = 0; k < 5; k++) {
            if (!(shown >> k & 1)) continue;
            u32 hidden = covered(r->windows[k / 2] >> (k & 1) * 4 & 15, k == 4 ? r->logic[1] & 3u : r->logic[0] >> k * 2 & 3u, w1, w2);
            u32 on = r->main >> k & ~(r->main_windows >> k & hidden) & 1;
            if (behind >> k & 1) on = !skip && !(r->sub_windows >> k & hidden & 1);
            if (on) bits |= on_gba[k];
        }
        if (!skip) { bits |= 0x20; p->adds |= (u8)(1 << place); }
        p->show[place] = (u16)(r->mode & 0x80 ? 0 : bits);
    }
    p->blend = p->amounts = p->fade = 0;
    behind &= on_screen;                /* an empty layer needs no mixing, and the backdrop can keep its colour */
    u32 first = 0, second = 0, dark = !*(u16 *)ppu.cgram, dim = (r->math & 0x20) && (half || !dark);
    u32 mixed = mixed_layers(r) & on_screen, closing = p->adds != 7 && p->adds && (r->math & 0x20) && dark && !(r->mode & 0x80);
    /* Mixing two layers needs a black backdrop here.  Rather no mix than a night sky without its colours. */
    if (half && dark && dim && behind && !(mixed & 16) && !nearly_black((u32)(r - reg_sets))) mixed = 0;
    for (int k = 0; k < 3; k++) if ((mixed | (dim ? behind : 0)) >> k & 1) first |= on_gba[k];
    u32 first_layers = 0;
    for (int k = 0; k < 3; k++) if (r->math >> k & 1) first_layers |= on_gba[k];
    if (closing && (first || mixed)) closing = (u32)window_closes((u32)(r - reg_sets));
    if (closing && first && layers_before_circle((u32)(r - reg_sets))) closing = p->adds = 0;
    if (!closing && (first || (mixed & 16))) {        /* the GBA mixes a layer with what is directly behind it */
        for (int k = 0; k < 5; k++) if (r->sub >> k & 1) second |= on_gba[k];
        if (!half || (dim && behind) || is_water(r)) second |= 0x20;
        p->blend = (u16)(first | 0x40 | second << 8);
        p->amounts = half ? 0x0808 : 0x1010;
        /* A layer at half its brightness, over a backdrop that shows the fixed colour where the layer has a hole.
         * Sprites that are mixed are so in every mode of the GBA's effects. */
        if (half && dark && dim && behind) {
            p->amounts = 8;
            if (mixed & ~16u) { p->amounts = 0x0808; p->adds = 0; }
            else if (mixed) { p->blend = (u16)(first | 0xc0 | (second & ~0x20u) << 8); p->amounts = 0x0808; p->fade = 8; }
        }
    } else if (light && !(r->mode & 0x80)) {
        p->blend = (u16)(0xa0 | (r->math & 16) | first_layers);
        p->fade = (u16)light;
        p->adds = 0;
    } else if (closing) {
        /* The backdrop has the fixed colour only in some places: make it black in the others. */
        p->blend = 0xe0;
        p->fade = 16;
        for (int place = 0; place < 3; place++) p->show[place] ^= 0x20;
    }
    if (r->bright < lit && (!closing || (p->show[2] & 31)) && !(r->mode & 0x80)) {
        p->blend = 0xff;
        p->fade = (u16)(16 - (16 * r->bright + lit / 2) / lit);
        for (int place = 0; place < 3; place++) p->show[place] |= 0x20;
    }
}

/* The layers that get two of the GBA's: with and without priority.  both: in how many rows one has both. */
u32 layers_to_split(u32 used, const int *both)
{
    u32 split = layers.split;
    if (affine) return 0;               /* with mode 7 there are only two other layers */
    if (used != 7) return used;
    int now = !(split & (split - 1)) && split ? __builtin_ctz(split) : 2;       /* there is room for one */
    for (int bg = 0; bg < 3; bg++) if (both[bg] * (bg ? 2 : 3) > both[now] * (now ? 2 : 3)) now = bg;
    return 1u << now;
}

/* sprites: which of the console's four sprite priorities the picture has.  seen: which kinds of tiles each layer
 * shows, 1 with and 2 without priority.  both: in how many rows it has both.  middle: the most important set. */
COLD void make_plans(u32 sprites, const u8 *seen, const int *both, u32 middle)
{
    static const u8 orders[6][3] = {{0, 1, 2}, {2, 0, 1}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 1, 0}};
    static u32 last;                    /* the order that was good for the last picture */
    u32 used = 0, split, present = sprites << S0, count;
    const RegSet *main = &reg_sets[middle];
    u8 depth[END], back[3], front[3];
    int best = 99;

    for (u32 k = 0; k < num_sets; k++)
        if (!(reg_sets[k].mode & 0x80) && !is_mode7(k)) used |= (reg_sets[k].main | only_sub(&reg_sets[k])) & mode_layers(&reg_sets[k]);
    split = layers_to_split(used, both);
    on_screen = 0x18;
    for (int bg = 0; bg < 3; bg++) {
        present |= (u32)(seen[bg] & 3) << bg * 2;
        if (affine || seen[bg] & 3) on_screen |= 1u << bg;
    }

    for (u32 k = 0; k < 6 && best; k++) {
        u32 try = (last + k) % 6, n = 0;
        u8 d[END], b[3] = {9, 9, 9}, f[3] = {9, 9, 9};
        memset(d, 3, sizeof d);
        for (int i = 0; i < 3; i++) {
            u32 bg = orders[try][i];
            if (!(used >> bg & 1)) continue;
            if (split >> bg & 1) f[bg] = (u8)n++;
            b[bg] = (u8)n++;
        }
        int bad = find_depths(main, present, b, f, d, 1);
        bad += view.bar_rows && orders[try][0] != 2;    /* the status bar should win against layers of the same depth */
        for (u32 s = 0; s < num_sets && bad < best; s++) {
            u8 other[END];
            memcpy(other, d, sizeof d);
            if (s != middle && !(reg_sets[s].mode & 0x80)) bad += find_depths(&reg_sets[s], present, b, f, other, 0);
        }
        if (bad >= best) continue;
        best = bad;
        memcpy(depth, d, sizeof d);
        memcpy(back, b, sizeof b);
        memcpy(front, f, sizeof f);
        count = try;
    }
    last = count;
    plan_faults = best;

    u32 slots = 0;                      /* places for maps that are taken */
    layers.used = (u8)used;
    layers.split = (u8)split;
    memset(layers.bg, 3, 4);
    memcpy(layers.back, back, 3);
    memcpy(layers.front, front, 3);
    for (int bg = 0; bg < 3; bg++) if (used >> bg & 1) {
        u32 slot = affine ? back[bg] : (u32)bg;
        layers.bg[back[bg]] = (u8)bg;
        layers.slot[back[bg]] = (u8)slot;
        slots |= 1u << slot;
    }
    for (int bg = 0; bg < 3; bg++) {
        if (front[bg] > 3) continue;
        u32 slot = (u32)__builtin_ctz(~slots);
        layers.bg[front[bg]] = (u8)bg;
        layers.slot[front[bg]] = (u8)slot;
        slots |= 1u << slot;
    }

    blend_sprites = 0;
    for (u32 k = 0; k < num_sets; k++) {
        const RegSet *r = &reg_sets[k];
        Plan *p = &plans[k];
        u8 d[END];
        memcpy(d, depth, sizeof d);
        if (k != middle) { memset(d, 3, S0); find_depths(r, present, back, front, d, 0); }
        make_plan(p, r);
        memcpy(p->depth, d, sizeof p->depth);
        if (p->blend && (r->main & r->math & 16)) blend_sprites = 1;
    }
    memcpy(sprite_depth, depth + S0, 4);
}

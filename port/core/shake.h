/* Included by snes.c, for tools/port/hand_smb3.py: tries a hand-written routine in states that play
 * does not reach.  At a call, some of the bytes the routine looks at get other values; then the generated
 * and the hand-written code run from there, and must leave the same behind.  Where the original
 * needs the hardware, goes astray or does not end, the state does not count.  The game goes on from
 * the real state. */
static struct Shaker {
    const u32 *places;                   /* addresses, count << 20 */
    const u8 *values;                    /* numbers the routine compares with */
    u32 num_places, num_values;
    u32 trials;                          /* still to do */
    u32 per_call, chance;                /* one call in `chance` is used */
    u32 wanted;                          /* registers somebody looks at, as register_bits() */
} shakers[65536];
struct ShakeReport { u32 tried, wrong, where, regs, wants, gives; char error[240]; } shake_report[65536];
static u32 shake_seed = 1;
static u8 shaken[3][0x22000];            /* before, changed, generated result */

void shake_routine(u32 n, const u32 *places, u32 num_places, const u8 *values, u32 num_values,
                   u32 trials, u32 per_call, u32 chance, u32 wanted)
{
    shakers[n] = (struct Shaker){places, values, num_places, num_values, trials, per_call, chance, wanted};
}
/* A byte that only has the values below n, or for n >= 0x80 only these bits; n + 0x100: and not 0.
 * 0xffff: stays as it is. */
static u16 shake_limits[0x2000];
void shake_limit(u32 a, u32 n) { shake_limits[a] = (u16)n; }
void shake_start(u32 seed) { shake_seed = seed | 1; }

static u32 shake_random(u32 n)
{
    shake_seed ^= shake_seed << 13; shake_seed ^= shake_seed >> 17; shake_seed ^= shake_seed << 5;
    return (shake_seed >> 3) % n;
}

static void shake_save(u8 *to) { memcpy(to, wram, 0x20000); memcpy(to + 0x20000, sram, 0x2000); }
static void shake_load(const u8 *from) { memcpy(wram, from, 0x20000); memcpy(sram, from + 0x20000, 0x2000); }

/* Runs up to the end of the routine; 0 if that does not work. */
static int shake_run(void (*fn)(Cpu *), const Cpu *start, u32 until)
{
    cpu = *start;
    cpu.cyc = 0;
    cpu.next = 3000000;                  /* master cycles: about eight frames */
    fn(&cpu);
    for (int n = 0; !failed && cpu.S <= until; n++) {
        const Entry *e = find_entry(cpu.pc);
        if (!e || n > 20000 || cpu.cyc >= 3000000) return 0;
        const Routine *r = &routines[e->routine];
        (r->generated ? r->generated : r->fn)(&cpu);
    }
    return !failed;
}

/* With HAND_DUMP=routine=file, the work RAM before, as it should be and as the C left it, at the first difference. */
static void shake_dump(const char *name, const u8 *before, const u8 *want, const u8 *got)
{
    static int done;
    const char *to = getenv("HAND_DUMP"), *file = to ? strchr(to, '=') : 0;
    if (done || !file || strncmp(name, to, (size_t)(file - to)) || name[file - to] > ' ') return;
    FILE *f = fopen(file + 1, "wb");
    if (!f) return;
    done = 1;
    fwrite(before, 1, 0x20000, f); fwrite(want, 1, 0x20000, f); fwrite(got, 1, 0x20000, f);
    fclose(f);
}

static void shake(const Routine *r)
{
    u32 id = (u32)(r - routines);
    struct Shaker *s = &shakers[id];
    struct ShakeReport *h = &shake_report[id];
    if (!s->trials || shake_random(s->chance) || !s->num_places) return;
    Cpu start = cpu;
    u8 bus = open_bus;
    unsigned waiting = num_owed;
    u32 wmadd = io.wmadd;
    u64 was_called = called_cycles;
    int left = left_it, was_asking = asking, was_summing = summing;
    struct Sum sum = picture_sum;
    asking = 0;
    summing = 2;                         /* nothing goes to the picture */
    calling = 1;
    shake_save(shaken[0]);
    for (u32 t = 0; t < s->per_call && s->trials; t++, s->trials--) {
        shake_load(shaken[0]);
        char changes[200] = "";
        for (u32 k = 1 + shake_random(1 + shake_random(8)); k; k--) {
            u32 p = s->places[shake_random(s->num_places)], a = (p & 0xfffff) + shake_random(p >> 20), v;
            u32 how = shake_random(8);
            u8 *at = a < 0x20000 ? &wram[a] : &sram[a & 0x1fff];
            if ((a >= 0x1a0 && a < 0x200) || (a < 0x2000 && shake_limits[a] == 0xffff)) continue;
            v = how < 3 && s->num_values ? s->values[shake_random(s->num_values)] + shake_random(3) - 1
                : how == 3 ? (u32)*at + shake_random(3) - 1 : how == 4 ? 0 : how == 5 ? 0x80u << shake_random(2)
                : how == 6 ? shake_random(8) : shake_random(256);
            if (a < sizeof shake_limits && shake_limits[a]) {
                u32 n = shake_limits[a] & 0xff;
                v = n < 0x80 ? (u8)v % n : v & n;
                if (!v && shake_limits[a] > 0xff) v = 1;
            }
            *at = (u8)v;
            size_t used = strlen(changes);
            snprintf(changes + used, sizeof changes - used, " %X=%02X", a, v & 255);
        }
        shake_save(shaken[1]);
        open_bus = bus; io.wmadd = wmadd;
        if (!shake_run(r->generated, &start, start.S)) { failed = 0; error[0] = 0; continue; }
        Cpu want = cpu;
        shake_save(shaken[2]);
        shake_load(shaken[1]);
        open_bus = bus; io.wmadd = wmadd;
        int ok = shake_run(r->fn, &start, start.S);
        num_owed = waiting;
        h->tried++;
        if (!ok || cpu.pc != want.pc || cpu.S != want.S) {
            if (!h->wrong++) { h->where = ~0u; snprintf(h->error, sizeof h->error, "%.36s%.199s", failed ? error : "does not come back", changes); }
            failed = 0; error[0] = 0;
            continue;
        }
        u32 regs = register_bits(&want, &cpu);
        if (regs & ~h->regs & s->wanted && !h->wrong) memcpy(h->error, changes, sizeof changes);
        h->regs |= regs;
        for (u32 a = 0; a < 0x22000; a++) {
            if (a == 0x100) a = want.S + 1;
            u8 *now = a < 0x20000 ? &wram[a] : &sram[a - 0x20000];
            if (!(a & 7) && !memcmp(shaken[2] + a, now, 8)) { a += 7; continue; }
            if (shaken[2][a] == *now) continue;
            shake_dump(r->name, shaken[1], shaken[2], wram);
            if (!h->wrong++) { h->where = a; h->wants = shaken[2][a]; h->gives = *now; memcpy(h->error, changes, sizeof changes); }
            break;
        }
    }
    shake_load(shaken[0]);
    calling = 0;
    failed = 0;
    asking = was_asking;
    summing = was_summing;
    picture_sum = sum;
    left_it = left;
    called_cycles = was_called;
    num_owed = waiting;
    open_bus = bus;
    io.wmadd = wmadd;
    cpu = start;
}

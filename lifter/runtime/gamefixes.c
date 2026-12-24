/* Fixes for bugs in the original game (not in this runtime), applied as
 * guest hooks: the lifted code calls guest_hook(c, ip) before each
 * HOOK_SITE instruction (scripts/lift_boot.sh collects the sites; a new one
 * needs a re-lift).  Each fix names the community patch that documents it.
 * PROSTREET_GAMEFIXES=0 turns them all off. */
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <string.h>
#include "cpu.h"
#include "rt.h"

#ifndef HOOK_SITE
#define HOOK_SITE(va) (va##u)
#endif
#ifndef HOOK_RETURN_SITE
#define HOOK_RETURN_SITE(va) (va##u)
#endif

uint32_t com_backbuffer(void);                 /* com.c */
int com_surf_desc(uint32_t s, uint32_t d[6]);

static int fixes_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("PROSTREET_GAMEFIXES"); on = !(e && *e == '0'); }
    return on;
}

int gamefix_hook(CPU *c, uint32_t ip) {
    switch (ip) {
    /* The display settings are copied from the template at 0x00990598 (width
     * +0x6c, height +0x70), which asks for 800x600: the game then started
     * there whatever the registry's g_Width and g_Height said.  Put the size
     * the page asked for (NFSU2_WIDTH/HEIGHT) into the template first. */
    case HOOK_SITE(0x00708442): {
        const char *w = getenv("NFSU2_WIDTH"), *h = getenv("NFSU2_HEIGHT");
        if (fixes_on() && w && h && atoi(w) >= 640 && atoi(h) >= 480) {
            MR32(0x00990598u + 0x6c) = (uint32_t)atoi(w);
            MR32(0x00990598u + 0x70) = (uint32_t)atoi(h);
        }
        return 1;
    }
    /* Patch 1.1 caps races at 30 fps: the main loop's limiter (sub_004b41f0)
     * busy-waits until 33.3 ms (the float at 0x009faaf0, used by nothing
     * else) have passed since the last frame.  ThirteenAG's NFS ProStreet
     * FusionFix removes the wait, and so does this (a wait of 0 ms).  The lap clock kept real time and the car
     * accelerated as at 60 fps with races running at about 90. */
    case HOOK_SITE(0x004b42a0):
        if (fixes_on()) { float ms = 0.0f; uint32_t bits; memcpy(&bits, &ms, 4); MR32(0x009faaf0u) = bits; }
        return 1;
    /* TrackStreamer::HandleLoading (sub_00748820): for one section (2500) it
     * sets the local flag [esp+0x13] and then allocates the section from the
     * main pool (0x748a10, sub_00435e90), which runs out: the game reports a
     * fatal error and, in this runtime, faults in its error path
     * (sub_006d2c70) when a race loads.  ThirteenAG's NFS ProStreet FusionFix
     * removes both tests of the flag (NOP 0x7489fd, jmp 0x748a09 -> 0x748a20)
     * so every section takes the streamer's own pool; the flag is read only
     * by these two tests, so clearing it before each does the same. */
    case HOOK_SITE(0x007489f8):
    case HOOK_SITE(0x00748a09):
        if (fixes_on()) MR8(c->esp + 0x13) = 0;
        return 1;
    /* Not a game bug: a dumped-process leftover.  The main pool's free
     * (sub_00436130) looks a block up in the external regions (0x00b4d9fc,
     * 16-byte slots to 0x00b4dbfc: region at +8, length at +0xc) and
     * otherwise expects its own block header (magic byte 0x22 at -0xb); it
     * asserts (mov [0],ebx) when neither holds.  Blocks the dumped process
     * allocated have neither in this run (their memory was not in the dump),
     * and statics still pointing at them get freed when a race loads.  Such a
     * free is skipped: the routine's own NULL test returns early. */
    case HOOK_SITE(0x00436147): {
        uint32_t p = c->esi;
        {   /* PROSTREET_FREE_WATCH=LO-HI (debugging): report frees in a range */
            static int fw = -1; static uint32_t flo, fhi;
            if (fw < 0) { const char *e = getenv("PROSTREET_FREE_WATCH"); char *q; fw = 0;
                          if (e) { flo = (uint32_t)strtoul(e, &q, 16); if (*q == '-') { fhi = (uint32_t)strtoul(q + 1, NULL, 16); fw = 1; } } }
            if (fw && p >= flo && p < fhi) {
                fprintf(stderr, "[free-watch] free(%#x)\n", p);
                if (mem_is_committed(c->esp)) guest_backtrace(c, 10);
            }
        }
        if (!p || !mem_is_committed(p - 0x14)) return 1;
        for (uint32_t slot = 0x00b4d9fcu; slot < 0x00b4dbfcu; slot += 0x10) {
            uint32_t r = MR32(slot);
            if (r && mem_is_committed(r + 0x10) && p >= MR32(r + 8) && p - MR32(r + 8) < MR32(r + 0xc)) return 1;
        }
        if (MR8(p - 0xb) == 0x22) return 1;
        static unsigned n;
        if (n++ < 20) fprintf(stderr, "pool: free of %#x skipped (no block header: a dumped-process block)\n", p);
        c->esi = 0;
        return 1;
    }
    /* Not a fix: the pool allocator's out-of-memory report (sub_00435eb0
     * prints it through sub_004324e0 and then asserts); the game's own
     * output goes nowhere here, so print it. */
    case HOOK_SITE(0x004360fc): {
        uint32_t sp = c->esp;   /* fmt, pool name, 0, what, size... pushed in reverse */
        const char *pool = mem_is_committed(MR32(sp + 4)) ? (const char *)g_mem + MR32(sp + 4) : "?";
        fprintf(stderr, "pool: ERROR out of memory in pool %.40s: args %#x %#x %#x %#x (total? %u)\n",
                pool, MR32(sp + 8), MR32(sp + 12), MR32(sp + 16), MR32(sp + 20), MR32(sp + 24));
        return 1;
    }
    /* Not a game bug: the render command queue between the game thread and the
     * render thread (0x00ffc9f0: count +0, executed +4, write pointer +0x14,
     * read pointer +0x18).  sub_006d1590 copies a command, stores its function
     * and size, then publishes it (write pointer, count++); sub_006d15e0 checks
     * the count and pointers, then reads the function.  x86 keeps those
     * stores in order for the other thread; an ARM host (the VM, Apple
     * Silicon, a browser's wasm threads) need not, and the render thread
     * called a NULL command while a Race Day hub loaded.  A release fence
     * before the publish and an acquire fence before the read restore the
     * order the code relies on.  Always on (PROSTREET_GAMEFIXES does not
     * apply). */
    case HOOK_SITE(0x006d15d2):
        atomic_thread_fence(memory_order_release);
        return 1;
    case HOOK_SITE(0x006d1607):
        atomic_thread_fence(memory_order_acquire);
        return 1;
    /* Not a fix: the chunk loader (sub_006d2c70) asserts with mov [0],0 when
     * no handler accepts a chunk; say which chunk before it does. */
    case HOOK_SITE(0x006d2d23):
        fprintf(stderr, "chunk loader: no handler for chunk %08x (size %#x) at %#x\n",
                mem_is_committed(c->edi) ? MR32(c->edi) : 0, mem_is_committed(c->edi + 4) ? MR32(c->edi + 4) : 0, c->edi);
        {   /* the buffer being parsed: sub_006d2c70(ptr, size, section) */
            uint32_t p = MR32(c->esp + 0x118), n = MR32(c->esp + 0x11c), sec = MR32(c->esp + 0x120);
            fprintf(stderr, "chunk loader: buffer %#x size %#x; first words:", p, n);
            for (uint32_t k = 0; k < 8 && mem_is_committed(p + 4 * k); k++) fprintf(stderr, " %08x", MR32(p + 4 * k));
            fprintf(stderr, "\nchunk loader: section %#x:", sec);
            for (uint32_t k = 0; k < 24 && mem_is_committed(sec + 4 * k); k++) fprintf(stderr, " %08x", MR32(sec + 4 * k));
            fprintf(stderr, "\n");
        }
        return 1;
    }
    return 0;
}

/* The width of a line of text (sub_005a1c60: thiscall on the font; string, flags, longest width, whether to stop at a
 * word).  The game's layout measures every string on the screen again for every frame, letter by letter with a search
 * for each pair: a fifth of the main thread's time in the race day's venue.  The answers are kept, found by the string,
 * the arguments and the font's header; every 256th use measures again, in case a font's tables changed under it.
 * Returns 1 with the width on the FPU stack.  PROSTREET_TEXT_WIDTHS=0 turns it off, =2 checks every answer. */
void sub_005a1c60(CPU *c);
static int text_width(CPU *c) {
    typedef struct { uint64_t key; float w; uint32_t uses; } Kept;
    static Kept *kept; static CPU *owner; static int on = -1, inside;
    static unsigned long checked, wrong;
    if (on < 0) { const char *e = getenv("PROSTREET_TEXT_WIDTHS"); on = e ? atoi(e) : 1; }
    if (!on) return 0;
    if (!owner) { CPU *none = NULL; __atomic_compare_exchange_n(&owner, &none, c, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
    if (owner != c || inside) return 0;                        /* one thread's, so no lock */
    enum { N = 4096 };
    if (!kept && !(kept = calloc(N, sizeof *kept))) return 0;
    const uint32_t font = c->ecx, str = MR32(c->esp + 4);
    if (!str || !font) return 0;
    const uint32_t tab = MR32(font + 0x18);
    uint64_t h = 0xcbf29ce484222325ull;
    #define MIX(v) (h = (h ^ (uint32_t)(v)) * 0x9e3779b97f4a7c15ull, h ^= h >> 29)
    MIX(font); MIX(tab); MIX(MR32(c->esp + 8)); MIX(MR32(c->esp + 12)); MIX(MR8(c->esp + 16) | MR8(0xab256eu) << 8);
    if (tab) for (uint32_t o = 8; o < 0x20; o += 4) MIX(MR32(tab + o));
    uint32_t n = 0;
    for (uint32_t ch; n < 1024 && (ch = MR16(str + 2 * n)); n++) MIX(ch);
    #undef MIX
    if (n == 1024) return 0;
    h |= 1;
    Kept *k = &kept[h >> 32 & (N - 1)];
    const int have = k->key == h && ++k->uses & 255;
    if (have && on != 2) {
        FPUSH((double)k->w);
        POP32(c->eip); c->esp += 16;
        return 1;
    }
    inside = 1; sub_005a1c60(c); inside = 0;
    const float w = (float)ST(0);
    if (on == 2 && have && (checked++, memcmp(&w, &k->w, 4)) && wrong++ < 5) fprintf(stderr, "text widths: kept %g, now %g\n", k->w, w);
    if (on == 2 && have && checked % 100000 == 0) fprintf(stderr, "GRCHECK: text widths checked %lu, wrong %lu\n", checked, wrong);
    k->key = h; k->w = w; k->uses = 0;
    return 1;
}

/* Sites where the hook may finish the function (HOOK_RETURN_SITE; the lifted
 * code returns when this returns nonzero, after the hook popped the return
 * address and set eax). */
int gamefix_hook_ret(CPU *c, uint32_t ip) {
    switch (ip) {
    case HOOK_RETURN_SITE(0x005a1c60): return text_width(c);
    /* The screen's aspect ratio (sub_004bcae0, returned on the FPU stack).
     * Here it took the branch that returns the float at 0x00ac73b8, which is
     * 0: the game treated every screen as 4:3, so a 16:9 picture was the 4:3
     * one stretched, 3D view, HUD and menus alike.  Answer with the back
     * buffer's own shape. */
    case HOOK_RETURN_SITE(0x004bcae0): {
        uint32_t d[6], bb = com_backbuffer();
        if (!fixes_on() || !bb || !com_surf_desc(bb, d) || !d[3]) return 0;
        FPUSH((double)d[2] / (double)d[3]);
        POP32(c->eip);
        return 1;
    }
    /* EA's audio engine runs each voice's module chain here (sub_008b2cb0,
     * thiscall, 3 stack arguments; returns 1 to go on with the voice's second
     * stage, sub_008b5cf0).  The real code runs by default;
     * PROSTREET_AUDIO_VOICES=0 makes every voice produce nothing (return 0 at
     * once), the stand-in used before the AEMS banks were lifted and the CRT
     * rand() matched MSVC's. */
    case HOOK_RETURN_SITE(0x008b2cb0): {
        static int run = -1;
        if (run < 0) { const char *e = getenv("PROSTREET_AUDIO_VOICES"); run = !(e && *e == '0'); }
        if (run) {
            /* sub_008b2cb0(ecx voice, table, list entry, chain): log each new
             * chain's module table once (PROSTREET_AUDIO_TRACE=1) */
            static int trace = -1; static uint32_t seen[64]; static unsigned nseen;
            if (trace < 0) { const char *e = getenv("PROSTREET_AUDIO_TRACE"); trace = e && *e == '1'; }
            uint32_t tab = MR32(c->esp + 4), chain = MR32(c->esp + 12);
            if (trace && mem_range_committed(chain, 0x80) && MR8(chain + 0x46) > 16) {
                static unsigned nbad;
                if (nbad++ < 5) {
                    fprintf(stderr, "voices: chain %#x has count %u/%u on entry (table %#x, caller %#x):", chain,
                            MR8(chain + 0x45), MR8(chain + 0x46), tab, MR32(c->esp));
                    for (unsigned k = 0; k < 0x80; k += 4) fprintf(stderr, "%s%08x", k % 32 ? " " : "\n   ", MR32(chain + k));
                    fprintf(stderr, "\n");
                }
            }
            unsigned i;
            for (i = 0; i < nseen && seen[i] != chain; i++) ;
            if (trace && i == nseen && nseen < 64 && mem_range_committed(chain, 0x80)) {
                seen[nseen++] = chain;
                unsigned n = MR8(chain + 0x46);
                fprintf(stderr, "voices: chain %#x table %#x count %u/%u [+0x18]=%#x:", chain, tab, MR8(chain + 0x45), n, MR32(chain + 0x18));
                for (unsigned k = 0; k <= n && k < 8 && mem_range_committed(tab + 12 * k, 12); k++)
                    fprintf(stderr, " {%08x %08x %08x}", MR32(tab + 12 * k), MR32(tab + 12 * k + 4), MR32(tab + 12 * k + 8));
                fprintf(stderr, " inst:");
                for (unsigned k = 0; k <= n && k < 8; k++) fprintf(stderr, " %08x", MR32(chain + 0x4c + 4 * k));
                fprintf(stderr, "\n");
            }
            return 0;
        }
        POP32(c->eip);
        c->esp += 0xc;
        c->eax = 0;
        return 1;
    }
    }
    return 0;
}

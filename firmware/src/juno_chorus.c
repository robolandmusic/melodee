/* SPDX-License-Identifier: GPL-3.0-only
 * Part of a fork of Melodee: free software under the GNU General Public License, version 3 only (see LICENSE).
 * Portions Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * Adapted 2026-11-30 from the BBD chorus in fx.c (cho_bbd) of the Felucca fork github.com/mediaworkbench/Felucca
 * (GPL-3.0-only) and from fm106_chorus.h of fm-106 (PatttF, GPL-3.0-only, github.com/PatttF/fm-106), which is after
 * Ultramaster KR-106 (Kayrock Screenprinting, GPL-3.0). */
/* JUNO's chorus (P_JCHO: OFF, I, II, I+II), the instrument's MN3009 BBD chorus, one a part and stored with its sound as
 * a Juno-106 patch stores it. One line, two taps a triangle moves around 154 samples (3.5 ms): I 0.514 Hz +-81 samples
 * and II 0.863 Hz +-75, the taps in antiphase (wide); I+II 9.75 Hz +-9, rounded, both taps together (mono). A 9.7 kHz
 * low-pass before the line and one after each tap, read between samples (Hermite). Each side is 0.647 of the dry and
 * 0.943 of its tap. These are fm-106's figures; the fixed point, the Hermite read and the low-pass are Felucca's.
 *
 * What differs from them:
 *  - The swing: Felucca's tri * dep in 16.16 is half the samples its comment has. Here +-81 is +-81 samples.
 *  - It is an insert, not a send: mix.c runs it on the part's sum after MUTE and SOLO, before its level and pan. The
 *    middle goes on as the part's sum always did (the USB stem too); the side is added to the mix and the sends.
 *  - With SPREAD the dry keeps the voices' places; the line hears them all.
 *  - The line and the low-passes hold 4 bits below a sample's LSB, so 256 words do for fm-106's 1024 halfwords. A
 *    part's sum is far from clipping there: fm-106's soft limit before the line is left out, as is its 17.5 kHz model
 *    of the jack board (it filters the dry too, also with the chorus off).
 *
 * OFF costs nothing and changes no sample. Clicks: only what goes into the line fades (256 samples), the dry's share
 * with it, so the taps always play a faded copy. Another mode waits for the line to run empty. Out of silence the
 * setting is there at once. After the last voice the line rings out (JCHO_TAIL blocks), then all of it is cleared;
 * an engine switch fades it with the voices (voice.c XF_BLOCKS). */
#define JCHO_LEN 256u            /* samples */
#define JCHO_MASK (JCHO_LEN - 1u)
#define JCHO_MID 154
#define JCHO_SWING 81            /* the widest */
#define JCHO_TAIL 10u            /* blocks: silence in, then silence out */
#define JCHO_DRY 42418u          /* Q16: 21209 / 32768 of the dry .. */
#define JCHO_WET 61784u          /* .. and 30892 / 32768 of the side's tap */
#define JCHO_MAX 884000          /* a part's sum at most (mix.c mix_level) */
_Static_assert(JCHO_LEN > JCHO_MID + JCHO_SWING + 3 && JCHO_MID > JCHO_SWING + 1, "the taps stay inside the line");
_Static_assert(JCHO_TAIL * CTL >= JCHO_LEN + 32u, "the tail: the whole line and the low-passes");

typedef struct {
    int32_t line[JCHO_LEN];      /* 1/16 of a sample's LSB, as the low-passes */
    int32_t side[CTL];           /* the block's side: (left - right) / 2 */
    int32_t f[6];                /* the low-passes: before the line, after the left tap, after the right one */
    uint32_t w, ph;              /* the line's next word, the LFO */
    int32_t g;                   /* 0 .. 32768: what goes into the line, and the dry's way to its share */
    uint8_t mode;                /* the one running, 0 none */
    uint8_t tail;                /* blocks until the line is empty */
    uint8_t on;                  /* the block before had a voice */
} juno_cho_t;

static const struct { uint32_t inc; int32_t dep; } JCHO[3] = {
    {50098u, JCHO_SWING},        /* I: the LFO's step a sample, its swing in samples */
    {84114u, 75},                /* II */
    {950112u, 9},                /* I+II */
};

/* the line d16 (16.16 samples) + 1 sample before w, 4-point Hermite */
static inline __attribute__((always_inline)) int32_t jcho_tap(const int32_t *line, uint32_t w, int32_t d16)
{
    uint32_t r = w - 1u - (uint32_t)(d16 >> 16), f = (uint32_t)d16 & 0xFFFFu;
    int32_t y0 = line[(r + 1u) & JCHO_MASK], y1 = line[r & JCHO_MASK];
    int32_t y2 = line[(r - 1u) & JCHO_MASK], y3 = line[(r - 2u) & JCHO_MASK];
    int32_t c1 = (y2 - y0) >> 1, c2 = y0 - y1 + (y2 - y1) - ((y1 - 2 * y2 + y3) >> 1);
    int32_t c3 = ((y3 - y0) >> 1) + y1 - y2 + ((y1 - y2) >> 1);
    return mulq16(mulq16(mulq16(c3, f) + c2, f) + c1, f) + y1;
}

/* 2nd-order low-pass, 9.7 kHz (TPT state variable) */
static inline __attribute__((always_inline)) int32_t jcho_lp(int32_t *s, int32_t x)
{
    int32_t v1 = mulq16(s[0], 23068u) + mulq16(x - s[1], 19054u), v2 = s[1] + mulq16(v1, 54138u);
    s[0] = 2 * v1 - s[0];
    s[1] = 2 * v2 - s[1];
    return v2;
}

/* one block of c (its mode is not 0): the part's sum b (in: the dry, 0 = silence; out: the middle) and, with SPREAD, d
 * (its left voices, so that 2 d - b is the dry's side there: mix.c mix_spread), c->side. gt: where c->g goes. The wet's
 * level goes from .. to over the block (Q15). k: the part's place in the dither */
static void jcho_block(juno_cho_t *c, int32_t *b, int32_t *d, uint32_t n, uint32_t sound, int32_t gt, uint32_t from,
                       uint32_t to, uint32_t k)
{
    uint32_t i, w = c->w, ph = c->ph, inc = JCHO[c->mode - 1u].inc, lv = from, both = c->mode == 3u;
    int32_t f[6], g = c->g, dep = JCHO[c->mode - 1u].dep * 2, dl = ((int32_t)to - (int32_t)from) / (int32_t)n;
    int32_t *line = c->line, *side = c->side;
    for (i = 0; i < 6u; i++)
        f[i] = c->f[i];
    for (i = 0; i < n; i++) {
        int32_t dry = sound ? b[i] : 0, x = clamp(dry, -JCHO_MAX, JCHO_MAX) * 16, tri, l, r, m;
        uint32_t wet = JCHO_WET, gd;
        g += clamp(gt - g, -128, 128);
        line[w & JCHO_MASK] = jcho_lp(f, mulq16(x, (uint32_t)g << 1));
        ph += inc;
        tri = (int32_t)(ph >> 16) - 32768;
        tri = ((tri < 0 ? -tri : tri) - 16384) * 2;     /* -32768 .. 32768 */
        if (both)                                       /* its corners rounded: 1.5 x - 0.5 x^3 */
            tri = (tri * (49152 - ((tri * tri) >> 16))) >> 15;
        m = tri * dep;                                  /* 16.16 samples */
        l = jcho_lp(f + 2, jcho_tap(line, w, JCHO_MID * 65536 + m));
        r = both ? l : jcho_lp(f + 4, jcho_tap(line, w, JCHO_MID * 65536 - m));
        w++;
        if (lv != 32768u || dl) {
            wet = (wet * lv) >> 15;
            lv += (uint32_t)dl;
        }
        gd = 65536u - (((65536u - JCHO_DRY) * (uint32_t)g) >> 15);
        b[i] = dith_cut(mulq16(x, gd) + mulq16((l + r) >> 1, wet), 4, i + k);
        side[i] = dith_cut(mulq16((l - r) >> 1, wet), 4, i + k + 16u);
        if (d)
            d[i] = (b[i] + (sound ? mulq16(2 * d[i] - dry, gd) : 0)) >> 1;
    }
    for (i = 0; i < 6u; i++)
        c->f[i] = f[i];
    c->w = w; c->ph = ph; c->g = g;
}

/* c's next block at the setting want (0 .. 3): b, d, n, from, to and k as jcho_block's, nr the voices in b. The side,
 * or 0 with b and d as they were: nothing to add */
static const int32_t *jcho_run(juno_cho_t *c, uint32_t want, int32_t *b, int32_t *d, uint32_t n, uint32_t nr,
                               uint32_t from, uint32_t to, uint32_t k)
{
    int32_t gt;
    if (!c->tail) {                                     /* an empty line: the setting takes over .. */
        if (!c->on) {                                   /* .. out of silence at once */
            c->mode = (uint8_t)want;
            c->g = want ? 32768 : 0;
        } else if (c->mode != want) {                   /* .. under sounding voices from nothing */
            c->mode = (uint8_t)want;
            c->g = 0;
        }
    }
    c->on = nr != 0;
    if (!c->mode)
        return 0;
    if (!nr && !c->tail) {                              /* silence: the LFO runs on */
        c->ph += JCHO[c->mode - 1u].inc * n;
        return 0;
    }
    gt = want == c->mode ? 32768 : 0;
    if (nr && (c->g || gt))
        c->tail = JCHO_TAIL;
    else if (c->tail)
        c->tail--;
    jcho_block(c, b, d, n, nr, gt, from, to, k);
    if (!to) {                                          /* an engine switch's fade is over */
        c->tail = 0;
        c->on = 0;
    }
    if (!c->tail) {                                     /* empty, but for rounding: exact silence from here */
        memset(c->line, 0, sizeof c->line);
        memset(c->f, 0, sizeof c->f);
    }
    return c->side;
}

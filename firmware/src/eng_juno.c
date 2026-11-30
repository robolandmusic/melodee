/* SPDX-License-Identifier: GPL-3.0-only
 * Part of a fork of Melodee: free software under the GNU General Public License, version 3 only (see LICENSE).
 * Ported 2026-11-30 from eng_dco.c of the Felucca fork github.com/mediaworkbench/Felucca (GPL-3.0-only). */
/* JUNO (engine 22): a Juno-106 voice, after fm-106 (PatttF, GPL-3.0-only), the port of Ultramaster KR-106 (Kayrock
 * Screenprinting, GPL-3.0) to the FM-1: dco_dsp.c has the models, dco_tables.h their measured data (both unchanged from
 * the Felucca fork); this file is the engine around them.
 *
 * EDIT 1 (DCO): WAVE (OFF PLS SAW P+S), PW (the pulse's width, 50 .. 95 %; the track's LFO / ENV -> SHP move it: PWM),
 *   SUB (the square an octave down), NOIS. EDIT 2 (VCF): CUT, RES (it self-oscillates near 127), KEY (key tracking,
 *   around middle C), HPF (BOOST FLAT 236 754). The track's ENV -> FLT and LFO -> FLT move the cutoff (63 sweeps the
 *   whole range, as a Juno's ENV slider at 10), ENV -> PIT, LFO -> PIT the DCO.
 * The JUNO page: RANGE (16' 8' 4'); VCA, the instrument's switch: ENV is the track's ADSR on the VCA; GATE is full
 *   while the key is held and shut within a block of its release, the ADSR still moving the filter (voice.c keeps it
 *   for ENV -> FLT / PIT / SHP); CHORUS (OFF, I, II, I+II: juno_chorus.c). They are P_JRANGE, P_JVCA and P_JCHO
 *   (core.h), three of the retired DIGITAL engine's operator values: no engine one can pick reads them, and they are
 *   stored everywhere already, so no saved layout changes.
 * The envelope and the LFO are the track's (voice.c); the presets' Juno values are converted to them.
 *
 * What differs from the Felucca fork's engine:
 *  - A voice's filters live in the part's working state (juno_part_t), not in voice_t, which has fewer slots here.
 *  - Each voice has its own noise generator (one a part there): the voices of a part may render on both cores.
 *  - The values EDIT 1 and 2 hold come in as p (the batch queue's copy, taken with the modulation matrix applied).
 *  - Its third VCA mode (an ADSR of its own, beyond a Juno, which no preset uses) is left out, as are its presets' FX
 *    sends: the chorus is the sound's own here, in the mode its Juno-106 patch has (JUNO_CHO).
 * Four voices a part (.poly), each three points of the shared voice budget: the Felucca fork measured a voice at about
 * 7.5 .. 9 % of an FM-1. Not measured on Melodee yet, nor is the chorus (one a part, whatever its voices). */
#include "dco_dsp.c"
#include "juno_chorus.c"

#define JUNO_POLY 4u
#define JUNO_UNITS 3u
#define JUNO_BATCH_COST 3000u    /* the two-core split's estimate (audio_batch.h: Prophet 3100, CZ 2100); not measured */
#define JUNO_NOISE_SEED 0x3C6EF372
#define JUNO_KNEE 16000          /* the voice at 3/8 of the card's level, added << 1: bigger sums (+ SUB, the BOOST's bass)
                                  * and the resonance's peaks go softly into this knee, 2 x VOICE_FS at most, then the
                                  * VCA's coupling capacitor takes out what that clipping leaves of DC. Its output stays
                                  * below 65536, so voice_amp's 32-bit product (x VOICE_FS) cannot overflow */

typedef struct {
    int32_t z[4];                /* the VCF's stages (Q24) */
    int32_t hp1, hp2;            /* the HPF's states */
    int32_t dco, dcv;            /* the coupling capacitors after the DCO and the VCA */
    int32_t nlp, nst;            /* the noise's low-pass and its generator (0: not seeded yet) */
    uint32_t sub;                /* the sub's flip-flop */
} juno_voice_t;
typedef struct {
    juno_voice_t v[JUNO_POLY];
    juno_cho_t cho;
    uint8_t range, gate, chorus; /* RANGE, VCA GATE and CHORUS as JUNO's last block had them (juno_latch) */
} juno_part_t;
static juno_part_t *juno_part(uint32_t part);          /* engines.c: the part's working state (taken if need be) .. */
static int juno_part_live(uint32_t part);              /* .. and whether it has been */

static const char *const N_JUNO_WAVE[] = {"OFF", "PLS", "SAW", "P+S"};
static const char *const N_JUNO_HPF[] = {"BOOST", "FLAT", "236", "754"};

static juno_voice_t *juno_voice(const track_t *t, const voice_t *v)
{
    uint32_t i = (uint32_t)(v - t->v);
    juno_part_t *P = i < JUNO_POLY ? juno_part((uint32_t)(t - trk)) : 0;
    return P ? &P->v[i] : 0;
}

/* An engine switch writes the new engine's values at once, and JUNO's voices and chorus fade out under them (voice.c's
 * pe_old keeps EDIT 1 and 2 alone): RANGE, VCA and CHORUS stay as they were until then */
static void juno_latch(const track_t *t, juno_part_t *P)
{
    if (t->eng_req != ENGI_JUNO)
        return;
    P->range = (uint8_t)clamp(t->p[P_JRANGE], 0, 2);
    P->gate = t->p[P_JVCA] == 1;
    P->chorus = (uint8_t)clamp(t->p[P_JCHO], 0, 3);
}

static void juno_note_on(track_t *t, voice_t *v)
{
    juno_voice_t *S = juno_voice(t, v);
    int32_t nst;
    if (!S || v->env || v->env_out)                     /* a sounding voice (a retrigger) keeps its filters */
        return;
    nst = S->nst;
    memset(S, 0, sizeof *S);                            /* a fresh voice: from rest, its noise going on */
    S->nst = nst ? nst : JUNO_NOISE_SEED + (int32_t)(v - t->v) * 0x1F35;
    v->ph[0] = 0;
    /* a sound of the resonance alone (no wave, sub or noise): its filter starts ringing (fm-106) */
    if (!(t->p[P_E0] & 3) && t->p[P_E2] <= 0 && t->p[P_E3] <= 0 && t->p[P_E5] > 80)
        S->z[0] = 50 << 9;
}

static void juno_render_into(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m, const int16_t *p)
{
    juno_voice_t *S = juno_voice(t, v);
    uint32_t inc = m->inc, ph = v->ph[0], sub, i, epw;
    uint32_t wave = (uint32_t)clamp(p[P_E0], 0, 3), hpf = (uint32_t)clamp(p[P_E7], 0, 3);
    int32_t z[4], s1, s2, dco, dcv, nlp, nst;
    int32_t pw, pdc, subg, noig, key, dac, inj = 0, rg;
    dco_vcf_t c;
    if (!S)
        return;
    rg = juno_part((uint32_t)(t - trk))->range;          /* (juno_amp, before any voice renders) */
    sub = S->sub & 1u;
    s1 = S->hp1; s2 = S->hp2; dco = S->dco; dcv = S->dcv; nlp = S->nlp;
    nst = S->nst ? S->nst : JUNO_NOISE_SEED;
    if (rg == 0)                                         /* RANGE 16' */
        inc >>= 1;
    else if (rg == 2)                                    /* 4' (at most Nyquist) */
        inc = inc >= 0x40000000u ? 0x7FFFFFFFu : inc << 1;
    for (i = 0; i < 4u; i++)
        z[i] = S->z[i];
    /* the pulse's width: PW + the track's shape modulation, 50 .. 95 % (the panel's limit: 105) */
    pw = clamp(p[P_E1] + ((m->shape - (64 << 8)) >> 8), 0, 105);
    epw = 0x7FFFFFFFu - (uint32_t)pw * 18407003u;       /* the comparator's threshold (inverted: ~(0.5 + pw)) */
    pdc = (pw * 18407003) >> 16;                         /* its DC (the coupling capacitor's steady state) */
    subg = p[P_E2] > 0 ? (DCO_SUB_LEVEL[clamp(p[P_E2], 0, 127)] * 24576) >> 15 : 0;
    noig = p[P_E3] > 0 ? DCO_NOISE_LEVEL[clamp(p[P_E3], 0, 127)] : 0;
    /* the DAC code (the D7811G's sum): CUT, the track's ENV / LFO -> FLT (m->cutoff, 1/256 of a CUT step: x 2 here),
     * KEY around middle C (the pitch x 3/8 as 8.8, as the D7811G scales it) */
    key = v->pitch16 * 6 - 60 * 16 * 6;
    key = (clamp(p[P_E6], 0, 127) * 2 * (key < 0 ? -key : key) >> 8) * (key < 0 ? -1 : 1);
    dac = (clamp(p[P_E4], 0, 127) << 7) + m->cutoff + key;
    dco_vcf_coef(&c, dac, p[P_E5]);
    if (p[P_E5] >= 120) {                                /* near silence: the thermal noise that starts a resonance, */
        int32_t e = (z[0] < 0 ? -z[0] : z[0]) + (z[1] < 0 ? -z[1] : z[1]) + (z[2] < 0 ? -z[2] : z[2]) + (z[3] < 0 ? -z[3] : z[3]);
        if ((e >> 9) < 50)                               /* only where it can ring, so no noise floor below */
            inj = 327 / (1 + (e >> 11));
    }

    for (i = 0; i < n; i++) {
        uint32_t prev = ph;
        int32_t b, x = 0, y;
        ph += inc;
        if (ph < prev)
            sub ^= 1u;                                   /* the flip-flop on the saw's reset */
        b = blep(ph, inc);
        if (wave & 2u)                                   /* SAW x 0.6 */
            x += (((int32_t)(ph >> 16) - 32768 - b) * 19660) >> 15;
        if (wave & 1u)                                   /* PLS x 0.5, band-limited at both edges, its DC out */
            x += ((ph < epw ? -32767 : 32767) - b + blep(ph - epw, inc) - pdc) >> 1;
        if (subg) {                                      /* SUB: its edge softened with the saw's reset */
            int32_t ab = b < 0 ? -b : b;
            x += ((((sub ? -32767 : 32767) * (32768 - (ab > 32768 ? 32768 : ab))) >> 15) * subg) >> 15;
        }
        if (noig) {                                      /* NOISE through 5.3 kHz, x 2.78 */
            nlp += (9300 * ((int32_t)(noise32(&nst) >> 16) - 32768 - nlp)) >> 15;
            x += (((nlp * noig) >> 15) * 45500) >> 14;
        }
        x = dco_dc(x, &dco);
        if (inj)
            x += (((int32_t)(noise32(&nst) >> 16) - 32768) * inj) >> 15;
        y = dco_hpf(clamp(dco_vcf_run(&c, z, x), -262143, 262143), hpf, &s1, &s2);
        y = dco_dc(soft_knee((y * 3) >> 3, JUNO_KNEE), &dcv);
        out[i] += voice_amp(y, m, i) << 1;
    }
    v->ph[0] = ph;
    for (i = 0; i < 4u; i++)
        S->z[i] = z[i];
    S->hp1 = s1; S->hp2 = s2; S->dco = dco; S->dcv = dcv; S->nlp = nlp; S->nst = nst;
    S->sub = sub;
}
static void juno_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    juno_render_into(t, v, out, n, m, t->p);
}

/* the VCA: ENV is the ADSR; GATE is full while the key is held (the pedal holds it too), and at its release 0, and the
 * voice ends (stage 4: voice.c ramps the block to 0, env_tick frees it next) */
static int32_t juno_amp(track_t *t, voice_t *v, int32_t adsr)
{
    juno_part_t *P = juno_part((uint32_t)(t - trk));
    if (!P)
        return 0;
    juno_latch(t, P);
    if (!P->gate)
        return adsr;
    if (!v->active)                                      /* taken for another part: this block fades it */
        return 0;
    if (v->gate)
        return 32767;
    v->stage = 4;
    return 0;
}
static uint32_t juno_units(const track_t *t) { (void)t; return JUNO_UNITS; }

/* the part's chorus (mix.c mix_part): b, d, n, nr, from and to as jcho_run's, and what it returns. A silent part that
 * has no working state yet takes none */
static __attribute__((noinline)) const int32_t *juno_chorus(const track_t *t, int32_t *b, int32_t *d, uint32_t n,
                                                            uint32_t nr, uint32_t from, uint32_t to)
{
    uint32_t part = (uint32_t)(t - trk);
    juno_part_t *P = nr || juno_part_live(part) ? juno_part(part) : 0;
    if (!P)
        return 0;
    juno_latch(t, P);
    return jcho_run(&P->cho, P->chorus, b, d, n, nr, from, to, part * 8u + 5u);
}
/* the chorus still has something in its line (voice.c engine_block: an engine switch then fades it) */
static int juno_ringing(const track_t *t)
{
    uint32_t part = (uint32_t)(t - trk);
    return t->engine == ENGI_JUNO && juno_part_live(part) && juno_part(part)->cho.tail != 0;
}

#include "juno_presets.h"        /* DCO_PRESETS, DCO_PX, JUNO_CHO */
_Static_assert(NELEM(DCO_PX) == NELEM(DCO_PRESETS) && NELEM(JUNO_CHO) == NELEM(DCO_PRESETS), "a row per preset");

static const engine_t ENG_JUNO = {
    .name = "JUNO",
    .page_title = {"DCO", "VCF"},
    .edit = {
        {"WAVE", F_ENUM, 0, 3, 2, N_JUNO_WAVE, 0},
        {"PW", F_PCT, 0, 127, 0, 0, 0},
        {"SUB", F_PCT, 0, 127, 0, 0, 0},
        {"NOIS", F_PCT, 0, 127, 0, 0, 0},
        {"CUT", F_PCT, 0, 127, 90, 0, 0},
        {"RES", F_PCT, 0, 127, 0, 0, 0},
        {"KEY", F_PCT, 0, 127, 64, 0, 0},
        {"HPF", F_ENUM, 0, 3, 1, N_JUNO_HPF, 0},
    },
    .presets = DCO_PRESETS,
    .npresets = NELEM(DCO_PRESETS),
    .note_on = juno_note_on,
    .render = juno_render,
    .amp = juno_amp,
    .units = juno_units,
    .knob = {P_E4, P_E5, P_ATK, P_REL},
    .poly = JUNO_POLY,
};

/* a factory preset's LFO, RANGE, VCA and CHORUS (apply_preset_to, after the rest: preset_t has no room for them) */
static void juno_track_loaded(track_t *t, uint32_t pi)
{
    const int8_t *x;
    if (t->eng_req != ENGI_JUNO)
        return;
    x = DCO_PX[pi % NELEM(DCO_PX)];
    t->p[P_LRATE] = x[0];
    t->p[P_LWAVE] = 1;                                   /* TRI */
    t->p[P_LFADE] = x[1];
    t->p[P_LD_PIT] = x[2];
    t->p[P_LD_FLT] = x[3];
    t->p[P_LD_SHP] = x[4];
    t->p[P_JRANGE] = (int16_t)(x[5] % 3);                /* 0 .. 2: 16' 8' 4' .. */
    t->p[P_JVCA] = (int16_t)(x[5] / 3);                  /* .. + 3 with the VCA a GATE */
    t->p[P_JCHO] = JUNO_CHO[pi % NELEM(JUNO_CHO)];
}

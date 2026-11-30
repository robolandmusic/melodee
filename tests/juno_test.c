/* SPDX-License-Identifier: GPL-3.0-only
 * JUNO engine test (firmware/src/eng_juno.c, dco_dsp.c) through hostsim.c. Adapted 2026-11-30 for this fork of Melodee
 * from dco_test.c of the Felucca fork github.com/mediaworkbench/Felucca (GPL-3.0-only); its limits are unchanged.
 * 1. pitch: SAW, PLS and P+S at RANGE 16' 8' 4' and the SUB alone (an octave down): within 0.5 %.
 * 2. no DC: every preset, 8 notes for 1 s each: |mean| < 1 % of a voice's full scale.
 * 3. bounded at the corners of WAVE, CUT, RES, KEY, SUB, NOIS and HPF: no voice sum beyond 2 x VOICE_FS a voice, no
 *    mix sample at full scale.
 * 4. a resonance alone rings by itself, also from the thermal noise alone; below RES 120 nothing to play is silent.
 * 5. the HPF's four positions at 55 Hz. 6. KEY tracks the keyboard. 7. a retrigger does not click.
 * 8. VCA GATE: the level holds at SUS 0 while the filter closes, no click, the voice free at once.
 * 9. four voices a part, three budget points each; UNISON's voices start apart.
 * 10. every preset sounds, loads its RANGE, VCA and CHORUS, and renders the same twice from the same state.
 * 11. the batch queue's path (its own copy of EDIT's values) renders the same samples as the direct one.
 * The fork's own, the chorus (juno_chorus.c):
 * 12. each mode's taps, measured with impulses: their middle, swing, rate and phase; the gains, the low-passes, bounds.
 * 13. OFF is untouched mono, I and II are wide, I+II is mono; with SPREAD the dry keeps its places.
 * 14. no click from a change of mode; out of silence it is there at once; after the last voice it rings out, then
 *     exact silence. 15. an engine switch fades the voices and the chorus as they were, also a chorus ringing alone. */
#define main hostsim_main
#include "hostsim.c"
#undef main

#define NFFT 8192

static int bad;
static void check(const char *what, int ok)
{
    printf("juno: %-100s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}
static void fresh(uint32_t preset)
{
    memset(trk, 0, sizeof trk);
    eng_state_reset();
    host_tracks_init();
    host_preset(&trk[0], ENGI_JUNO, preset);
}
/* track 1 JUNO with e[0..7], RANGE and VCA, a flat envelope (ATK 0, SUS full), no ENV / LFO amounts, POLY */
static void setup(const int16_t *e, int range, int vca)
{
    fresh(0);
    for (uint32_t i = 0; i < 8u; i++)
        trk[0].p[P_E0 + i] = e[i];
    trk[0].p[P_JRANGE] = (int16_t)range;
    trk[0].p[P_JVCA] = (int16_t)vca;
    trk[0].p[P_JCHO] = 0;
    trk[0].p[P_ATK] = 0;
    trk[0].p[P_SUS] = 127;
    trk[0].p[P_REL] = 10;
    trk[0].p[P_ED_FLT] = 0;
    trk[0].p[P_LD_PIT] = trk[0].p[P_LD_FLT] = trk[0].p[P_LD_SHP] = 0;
    trk[0].p[P_VOICE] = V_POLY;
}

static double Y[4 * FS], PS[NFFT / 2];

/* the voices' sum (track_render, before the mix) of note for n samples, after 0.1 s */
static void voice_render(uint32_t note, double *y, uint32_t n)
{
    static int32_t b[CTL];
    uint32_t i, k;
    trk_note_on(&trk[0], note, 100);
    for (i = 0; i < FS / 10u / CTL; i++)
        track_render(&trk[0], b, CTL);
    for (i = 0; i < n; i += CTL) {
        track_render(&trk[0], b, CTL);
        for (k = 0; k < CTL && i + k < n; k++)
            y[i + k] = b[k] / 32768.0;
    }
}
static double rms(const double *y, uint32_t n, double *mean)
{
    double s = 0, m = 0;
    uint32_t i;
    for (i = 0; i < n; i++) m += y[i];
    m /= n;
    for (i = 0; i < n; i++) s += (y[i] - m) * (y[i] - m);
    if (mean) *mean = m;
    return sqrt(s / n);
}

/* ------------------------------------------------------------ spectra --- */
static void fft(double *re, double *im, uint32_t n)
{
    uint32_t i, j, len;
    for (i = 1, j = 0; i < n; i++) {
        uint32_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            double t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (len = 2; len <= n; len <<= 1) {
        double a = -2 * M_PI / len;
        for (i = 0; i < n; i += len)
            for (j = 0; j < len / 2; j++) {
                double wr = cos(a * j), wi = sin(a * j);
                double xr = re[i + j + len / 2] * wr - im[i + j + len / 2] * wi;
                double xi = re[i + j + len / 2] * wi + im[i + j + len / 2] * wr;
                re[i + j + len / 2] = re[i + j] - xr; im[i + j + len / 2] = im[i + j] - xi;
                re[i + j] += xr; im[i + j] += xi;
            }
    }
}
static void spectrum(const double *y, double *ps)       /* the power spectrum (Hann) of NFFT samples */
{
    static double re[NFFT], im[NFFT];
    uint32_t i;
    for (i = 0; i < NFFT; i++) {
        re[i] = y[i] * (0.5 - 0.5 * cos(2 * M_PI * i / NFFT));
        im[i] = 0;
    }
    fft(re, im, NFFT);
    for (i = 0; i < NFFT / 2; i++) ps[i] = re[i] * re[i] + im[i] * im[i];
}
static double band_db(const double *ps, double lo, double hi)
{
    double p = 1e-30;
    for (uint32_t i = (uint32_t)(lo / FS * NFFT); i <= (uint32_t)(hi / FS * NFFT); i++) p += ps[i];
    return 10 * log10(p);
}
static double centroid(const double *ps)
{
    double s = 0, w = 0;
    for (uint32_t i = 1; i < NFFT / 2; i++) {
        s += ps[i];
        w += ps[i] * i * (double)FS / NFFT;
    }
    return s > 0 ? w / s : 0;
}
/* rising zero crossings a second, with a hysteresis of a tenth of the RMS */
static double crossing_hz(const double *y, uint32_t n)
{
    double h = rms(y, n, 0) * 0.1;
    uint32_t i, c = 0;
    int below = 0;
    for (i = 0; i < n; i++) {
        if (y[i] < -h) below = 1;
        else if (below && y[i] > h) { c++; below = 0; }
    }
    return (double)c * FS / n;
}

static void pitch(void)
{
    static const char *const WN[4] = {"OFF", "PLS", "SAW", "P+S"};
    double worst = 0, f, err;
    char what[160], at[64] = "";
    for (uint32_t w = 1; w <= 3u; w++)
        for (uint32_t rg = 0; rg < 3u; rg++) {
            int16_t e[8] = {(int16_t)w, 0, 0, 0, 127, 0, 0, 1};
            double want = 440.0 * pow(2.0, (double)rg - 1.0);
            setup(e, (int)rg, 0);
            voice_render(69, Y, 2 * FS);
            f = crossing_hz(Y, 2 * FS);
            err = fabs(f / want - 1);
            if (err > worst) { worst = err; snprintf(at, sizeof at, "%s at %.0f Hz: %.2f", WN[w], want, f); }
        }
    {   /* the SUB alone: an octave down */
        int16_t e[8] = {0, 0, 127, 0, 127, 0, 0, 1};
        setup(e, 1, 0);
        voice_render(69, Y, 2 * FS);
        f = crossing_hz(Y, 2 * FS);
        err = fabs(f / 220.0 - 1);
        if (err > worst) { worst = err; snprintf(at, sizeof at, "SUB at 220 Hz: %.2f", f); }
    }
    snprintf(what, sizeof what, "pitch: SAW PLS P+S at 16' 8' 4', SUB an octave down: worst %.2f %% %s", worst * 100,
             worst > 0.005 ? at : "");
    check(what, worst <= 0.005);
}

static void dc_and_bounds(void)
{
    static int32_t o[2 * CTL], b[CTL];
    uint32_t pi, i, j, k, worst_p = 0;
    double worst = 0;
    int32_t vmax = 0, omax = 0;
    char what[160];
    for (pi = 0; pi < ENG_JUNO.npresets; pi++) {
        double mean = 0, m1;
        for (k = 0; k < 8u; k++) {
            fresh(pi);
            trk[0].p[P_ATK] = 0;
            trk[0].p[P_SUS] = 127;
            voice_render(36 + 6 * k, Y, FS);
            rms(Y, FS, &m1);
            mean += m1 / 8;
        }
        if (fabs(mean) * 32768.0 / VOICE_FS > worst) { worst = fabs(mean) * 32768.0 / VOICE_FS; worst_p = pi; }
    }
    snprintf(what, sizeof what, "no DC: worst |mean| %.3f %% of a voice's full scale (%s)", worst * 100,
             ENG_JUNO.presets[worst_p].name);
    check(what, worst < 0.01);
    for (k = 0; k < 512u; k++) {                      /* WAVE x CUT x RES x KEY x SUB x NOIS x HPF corners */
        int16_t e[8] = {(int16_t)(k & 3u), 0, k & 64u ? 127 : 0, k & 128u ? 127 : 0, k & 4u ? 127 : 0,
                        k & 8u ? 127 : 0, k & 16u ? 127 : 0, (int16_t)(k & 32u ? (k & 256u ? 0 : 3) : 1)};
        for (uint32_t mixed = 0; mixed < 3u; mixed++) {   /* the voices' sum; the mix; the mix with chorus I */
            setup(e, 1, 0);
            trk[0].p[P_JCHO] = mixed == 2u;
            trk[0].p[P_LEVEL] = 127;
            for (i = 0; i < 6u; i++)
                trk_note_on(&trk[0], 24 + 12 * i, 127);
            for (i = 0; i < FS / 2u / CTL; i++) {
                if (mixed) {
                    mix_block(o, CTL);
                    for (j = 0; j < 2u * CTL; j++) omax = abs(o[j]) > omax ? abs(o[j]) : omax;
                } else {
                    track_render(&trk[0], b, CTL);
                    for (j = 0; j < CTL; j++) vmax = abs(b[j]) > vmax ? abs(b[j]) : vmax;
                }
            }
        }
    }
    snprintf(what, sizeof what, "bounded at the corners: voice sum peak %d (%u voices, limit %d), mix peak %d", vmax,
             JUNO_POLY, (int)(JUNO_POLY * 2 * VOICE_FS), omax);
    check(what, vmax < (int32_t)(JUNO_POLY * 2 * VOICE_FS) && omax < 32767);
}

static void resonance(void)
{
    static const int16_t E[8] = {0, 0, 0, 0, 64, 127, 64, 1};
    static int32_t b[CTL];
    double r, peak = 0, late = 0;
    int32_t any = 0;
    uint32_t i, k;
    char what[160];
    setup(E, 1, 0);
    voice_render(60, Y, 2 * FS);
    r = rms(Y + FS, FS, 0);
    for (i = 0; i < 2u * FS; i++) peak = fabs(Y[i]) > peak ? fabs(Y[i]) : peak;
    snprintf(what, sizeof what, "a resonance alone (RES 127, no wave) rings by itself: RMS %.1f dB, peak %.2f",
             20 * log10(r + 1e-12), peak * 32768.0 / VOICE_FS);
    check(what, 20 * log10(r + 1e-12) > -40 && peak * 32768.0 < 2.0 * VOICE_FS);
    setup(E, 1, 0);
    trk_note_on(&trk[0], 60, 100);
    juno_part(0)->v[0].z[0] = 0;                        /* no note-on seed: the thermal noise alone must start it */
    for (i = 0, peak = 0; i < 2u * FS / CTL; i++) {
        track_render(&trk[0], b, CTL);
        for (k = 0; k < CTL; k++) {
            peak = fabs((double)b[k]) > peak ? fabs((double)b[k]) : peak;
            if (i > FS / CTL) late = fabs((double)b[k]) > late ? fabs((double)b[k]) : late;
        }
    }
    snprintf(what, sizeof what, "the thermal noise alone starts the ring (peak %.0f, in the 2nd second %.0f)", peak, late);
    check(what, late > 500 && peak < 2.0 * VOICE_FS);
    setup(E, 1, 0);
    trk[0].p[P_E5] = 64;
    trk_note_on(&trk[0], 60, 100);
    for (i = 0; i < FS / CTL; i++) {
        track_render(&trk[0], b, CTL);
        for (k = 0; k < CTL; k++) any |= b[k];
    }
    check("RES 64, nothing to play: exactly silent (no noise floor)", !any);
}

static void hpf_and_key(void)
{
    double db[4], r[2];
    char what[200];
    for (uint32_t m = 0; m < 4u; m++) {
        int16_t e[8] = {2, 0, 0, 0, 127, 0, 0, (int16_t)m};
        setup(e, 1, 0);
        voice_render(33, Y, NFFT);                      /* A1: 55 Hz */
        spectrum(Y, PS);
        db[m] = band_db(PS, 50, 60);
    }
    snprintf(what, sizeof what, "HPF at 55 Hz against FLAT: BOOST %+.1f dB, 236 %+.1f dB, 754 %+.1f dB", db[0] - db[1],
             db[2] - db[1], db[3] - db[1]);
    check(what, db[0] - db[1] >= 5 && db[0] - db[1] <= 12 && db[2] < db[1] && db[3] < db[1] - 15);
    for (uint32_t k = 0; k < 2u; k++) {                 /* CUT 64: ~800 Hz at middle C; C2 and C4 */
        int16_t e[8] = {2, 0, 0, 0, 64, 0, (int16_t)(k ? 127 : 0), 1};
        double c0, c1;
        setup(e, 1, 0); voice_render(36, Y, NFFT); spectrum(Y, PS); c0 = centroid(PS);
        setup(e, 1, 0); voice_render(60, Y, NFFT); spectrum(Y, PS); c1 = centroid(PS);
        r[k] = c1 / c0;
    }
    snprintf(what, sizeof what, "KEY: the centroid two octaves up x %.2f at KEY 127 (tracking), x %.2f at KEY 0", r[1], r[0]);
    check(what, r[1] >= 3.0 && r[1] > r[0] * 1.3);
}

/* the largest sample step of a closed-filter saw just after the same note again, against its own steady steps */
static void retrigger(void)
{
    static int32_t b[CTL];
    int16_t e[8] = {2, 0, 0, 0, 30, 20, 0, 1};
    int32_t prev = 0, steady = 0, at = 0;
    char what[160];
    setup(e, 1, 0);
    trk[0].p[P_ATK] = 40;                               /* a soft attack: the envelope's restart is no step either */
    trk_note_on(&trk[0], 45, 100);
    for (uint32_t i = 0; i < FS / CTL; i++) {
        if (i == FS / 2u / CTL)
            trk_note_on(&trk[0], 45, 100);              /* the same note again: the sounding voice, retriggered */
        track_render(&trk[0], b, CTL);
        for (uint32_t j = 0; j < CTL; j++) {
            int32_t d = abs(b[j] - prev);
            prev = b[j];
            if (i > FS / 4u / CTL && i < FS / 2u / CTL) steady = d > steady ? d : steady;
            else if (i >= FS / 2u / CTL && i < FS / 2u / CTL + 4u) at = d > at ? d : at;
        }
    }
    snprintf(what, sizeof what, "a retrigger keeps the voice going: largest step %d after it, %d steady", at, steady);
    check(what, at <= steady * 3 / 2 + 8);
}

static void gate(void)
{
    static int32_t b[CTL];
    int16_t e[8] = {2, 0, 0, 0, 40, 0, 0, 1};
    double r_env = 0, r_on, r_late, c_early, c_late, f;
    int32_t prev = 0, early = 0, late = 0, on = 0, off = 0;
    uint32_t i, j, k, n = (FS + FS / 4u) / CTL * CTL, blocks = 0;
    char what[220];
    for (uint32_t mode = 0; mode < 2u; mode++) {        /* 0 ENV, 1 GATE, both 8' */
        setup(e, 1, (int)mode);
        trk[0].p[P_DEC] = 70;
        trk[0].p[P_SUS] = 0;
        trk[0].p[P_REL] = 60;
        trk[0].p[P_ED_FLT] = 63;
        trk_note_on(&trk[0], 45, 100);
        prev = 0;
        for (i = 0; i < n; i += CTL) {
            track_render(&trk[0], b, CTL);
            for (j = 0; j < CTL; j++) {
                int32_t d = abs(b[j] - prev);
                prev = b[j];
                Y[i + j] = b[j] / 32768.0;
                if (i < 2u * CTL) on = d > on ? d : on;
                else if (i < 32u * CTL) early = d > early ? d : early;
                else if (i >= n - FS / 4u) late = d > late ? d : late;
            }
        }
        if (!mode) {
            r_env = rms(Y + FS, FS / 10u, 0);
            on = early = late = 0;
        }
    }
    r_on = rms(Y + FS / 50u, FS / 20u, 0);
    r_late = rms(Y + FS, FS / 10u, 0);
    snprintf(what, sizeof what, "GATE: SUS 0 holds the level (RMS at 1 s %.4f, at 50 ms %.4f; ENV's at 1 s %.5f)", r_late, r_on,
             r_env);
    check(what, r_late > 0.2 * r_on && r_late > 10 * r_env);
    spectrum(Y, PS);                                    /* the harmonics against the fundamental (110 Hz) */
    c_early = band_db(PS, 300, 5000) - band_db(PS, 80, 150);
    spectrum(Y + FS, PS);
    c_late = band_db(PS, 300, 5000) - band_db(PS, 80, 150);
    snprintf(what, sizeof what, "GATE: the ADSR still closes the filter (%.1f dB at once, %.1f dB at 1 s)", c_early, c_late);
    check(what, c_late < c_early - 10);
    trk_note_off(&trk[0], 45);
    for (k = 0; k < 8u; k++) {
        uint32_t act = 0;
        track_render(&trk[0], b, CTL);
        for (j = 0; j < CTL; j++) {
            int32_t d = abs(b[j] - prev);
            prev = b[j];
            off = d > off ? d : off;
        }
        for (j = 0; j < NVOICE; j++) act += trk[0].v[j].active != 0;
        blocks += act != 0;
    }
    snprintf(what, sizeof what, "GATE: no click (step %d opening, %d shutting; %d, %d near), voice free after %u block(s)", on,
             off, early, late, blocks);
    check(what, on <= early * 3 / 2 + 8 && off <= late * 3 / 2 + 8 && blocks <= 2u);
    {
        int16_t s[8] = {2, 0, 0, 0, 127, 0, 0, 1};
        setup(s, 2, 1);
        voice_render(69, Y, 2 * FS);
        f = crossing_hz(Y, 2 * FS);
        snprintf(what, sizeof what, "GATE: 4' plays 880 Hz: %.2f Hz", f);
        check(what, fabs(f / 880.0 - 1) <= 0.005);
    }
    setup(e, 1, 1);
    trk_note_on(&trk[0], 45, 100);
    for (i = 0; i < 16u; i++) track_render(&trk[0], b, CTL);
    voice_kill(&trk[0].v[0]);
    track_render(&trk[0], b, CTL);
    check("GATE: a voice taken for another part fades within one block", !trk[0].v[0].active && !trk[0].v[0].env_out);
}

static void voices(void)
{
    static int32_t b[CTL];
    int16_t e[8] = {2, 0, 0, 0, 100, 0, 0, 1};
    uint32_t i, n = 0, same = 1;
    char what[120];
    setup(e, 1, 0);
    for (i = 0; i < 8u; i++)
        trk_note_on(&trk[0], 48 + 2 * i, 100);
    track_render(&trk[0], b, CTL);
    for (i = 0; i < NVOICE; i++) n += trk[0].v[i].active != 0;
    snprintf(what, sizeof what, "8 notes held: %u voices sound (the cap of %u), %u budget points", n, JUNO_POLY, voices_busy());
    check(what, n == JUNO_POLY && voices_busy() == JUNO_POLY * JUNO_UNITS);
    setup(e, 1, 0);
    trk[0].p[P_VOICE] = V_UNISON;
    trk[0].p[P_DETUNE] = 20;
    trk_note_on(&trk[0], 57, 100);
    for (i = 1; i < JUNO_POLY; i++)
        same &= trk[0].v[i].ph[0] == trk[0].v[0].ph[0];
    check("UNISON: its voices start at different phases", !same);
}

static void presets(void)
{
    static int32_t a[FS / 2 / CTL * CTL], b[CTL];
    uint32_t pi, i, k, pass, same = 1, sound = 1, range = 1, gates = 0, cho[4] = {0, 0, 0, 0};
    for (pi = 0; pi < ENG_JUNO.npresets; pi++) {
        int32_t peak = 0;
        for (pass = 0; pass < 2u; pass++) {
            fresh(pi);
            trk_note_on(&trk[0], 60, 100);
            for (i = 0; i < FS / 2 / CTL; i++) {
                track_render(&trk[0], b, CTL);
                for (k = 0; k < CTL; k++) {
                    if (pass) same &= a[i * CTL + k] == b[k];
                    a[i * CTL + k] = b[k];
                    peak = abs(b[k]) > peak ? abs(b[k]) : peak;
                }
            }
        }
        if (peak < 250) {
            printf("juno:   %s: peak %d\n", ENG_JUNO.presets[pi].name, peak);
            sound = 0;
        }
        range &= trk[0].p[P_JRANGE] + 3 * trk[0].p[P_JVCA] == DCO_PX[pi][5] && trk[0].p[P_LRATE] == DCO_PX[pi][0] &&
                 trk[0].p[P_JRANGE] <= JUNO_ED[0].max && trk[0].p[P_JVCA] <= JUNO_ED[1].max &&
                 trk[0].p[P_JCHO] == JUNO_CHO[pi] && trk[0].p[P_JCHO] <= JUNO_ED[3].max;
        gates += trk[0].p[P_JVCA] == 1;
        cho[trk[0].p[P_JCHO] & 3]++;
    }
    check("70 presets, each sounding", ENG_JUNO.npresets == 70u && sound);
    check("a preset brings its LFO, RANGE, VCA (some of them GATE) and CHORUS, within their ranges", range && gates > 0);
    check("the presets' choruses as fm-106's patches have them: 32 off, 24 I, 14 II",
          cho[0] == 32u && cho[1] == 24u && cho[2] == 14u && !cho[3]);
    check("the same state renders the same samples again (every preset)", same);
}

static void batch_parity(void)
{
    uint32_t same = 1;
    for (uint32_t pi = 0; pi < ENG_JUNO.npresets; pi++) {
        int32_t direct[CTL] = {0}, queued[CTL] = {0};
        juno_part_t state;
        uint32_t ph;
        voice_t *v = &trk[0].v[0];
        fresh(pi);
        trk_note_on(&trk[0], 60, 100);
        for (uint32_t i = 0; i < 40u; i++) { int32_t b[CTL]; track_render(&trk[0], b, CTL); }
        state = *juno_part(0);
        ph = v->ph[0];
        vmod_t m = {.inc = tuned_pitch_inc(960), .pitch16 = 960, .amp0 = 20000, .amp1 = 24000, .cutoff = 900,
                    .shape = 70 << 8, .envq15 = 9000};
        juno_render(&trk[0], v, direct, CTL, &m);
        *juno_part(0) = state;
        v->ph[0] = ph;
        engine_batch_t j = {.track = &trk[0], .voice = v, .engine = &ENG_JUNO, .modulation = m, .n = CTL};
        for (uint32_t k = 0; k < 8u; k++) j.engine_params[k] = trk[0].p[P_E0 + k];
        for (uint32_t k = 0; k < 8u; k++) trk[0].p[P_E0 + k] = ENG_JUNO.edit[k].min;   /* (the queue reads its copy) */
        engine_batch_kernel(&j, queued);
        same &= !memcmp(direct, queued, sizeof direct);
    }
    check("the batch queue's copy of EDIT's values renders the same samples (every preset)", same);
}

/* --------------------------------------------------------- the chorus --- */
#define IMP 512                  /* samples from one impulse to the next: past the longest delay */
static juno_cho_t CHO;

/* group delay (at DC) of the wet part of an impulse's response y (the dry is y[0]) */
static double wet_delay(const double *y)
{
    double s = 0, m = 0;
    for (uint32_t j = 20; j < IMP; j++) { s += y[j]; m += y[j] * j; }
    return s ? m / s : 0;
}
static double wet_db(const double *y, double hz)         /* the wet's level at hz against its level at DC */
{
    double re = 0, im = 0, dc = 0;
    for (uint32_t j = 20; j < IMP; j++) {
        re += y[j] * cos(2 * M_PI * hz / FS * j);
        im += y[j] * sin(2 * M_PI * hz / FS * j);
        dc += y[j];
    }
    return 10 * log10((re * re + im * im) / (dc * dc));
}

static void chorus_taps(void)
{
    static const double HZ[3] = {0.514, 0.863, 9.75};
    static const double FREQ[3] = {1000, 9700, 15000};
    static double l[IMP], r[IMP], dl[20 * FS / IMP];
    char what[220];
    for (uint32_t mode = 1; mode <= 3u; mode++) {
        double lo = 1e9, hi = -1e9, mid = 0, off = 0, first = 0, last = 0, rate, swing, db[3] = {0, 0, 0};
        uint32_t k, i, j, n = 20u * FS / IMP, crossings = 0;
        int32_t wide = 0;
        memset(&CHO, 0, sizeof CHO);
        for (k = 0; k < n; k++) {
            double dr;
            for (i = 0; i < IMP; i += CTL) {
                int32_t b[CTL] = {0};
                const int32_t *side;
                if (!i) b[0] = 400000;
                side = jcho_run(&CHO, mode, b, 0, CTL, 1, 32768, 32768, 0);
                for (j = 0; j < CTL; j++) {
                    l[i + j] = b[j] + side[j];
                    r[i + j] = b[j] - side[j];
                    wide |= side[j];
                }
            }
            dl[k] = wet_delay(l);
            dr = wet_delay(r);
            lo = dl[k] < lo ? dl[k] : lo;
            hi = dl[k] > hi ? dl[k] : hi;
            off = fabs(mode == 3u ? dl[k] - dr : (dl[k] + dr) / 2 - (JCHO_MID + 2.7)) > off ?
                  fabs(mode == 3u ? dl[k] - dr : (dl[k] + dr) / 2 - (JCHO_MID + 2.7)) : off;
            for (j = 0; j < 3u; j++) db[j] += wet_db(l, FREQ[j]) / n;
        }
        mid = (lo + hi) / 2;
        swing = (hi - lo) / 2;
        for (k = 1; k < n; k++)
            if (dl[k - 1] < mid && dl[k] >= mid) {
                double at = k - 1 + (mid - dl[k - 1]) / (dl[k] - dl[k - 1]);
                if (!crossings++) first = at;
                last = at;
            }
        rate = crossings > 1u ? (crossings - 1) / ((last - first) * IMP / FS) : 0;
        snprintf(what, sizeof what, "chorus %s: %.1f +-%.1f samples (want %.1f +-%d) at %.3f Hz (want %.3f)", N_JCHO[mode],
                 mid, swing, JCHO_MID + 2.7, (int)JCHO[mode - 1u].dep, rate, HZ[mode - 1u]);
        check(what, fabs(mid - (JCHO_MID + 2.7)) < 1.5 && fabs(swing - JCHO[mode - 1u].dep) < (mode == 3u ? 0.8 : 2.5) &&
                    fabs(rate / HZ[mode - 1u] - 1) < 0.01);
        snprintf(what, sizeof what, "chorus %s: %s (worst %.2f samples)", N_JCHO[mode],
                 mode == 3u ? "both taps together, mono" : "its taps in antiphase, wide", off);
        check(what, mode == 3u ? !wide && off < 1e-9 : wide && off < 1.5);
        snprintf(what, sizeof what, "chorus %s: the taps' low-passes: 1 kHz %.1f dB, 9.7 kHz %.1f dB, 15 kHz %.1f dB",
                 N_JCHO[mode], db[0], db[1], db[2]);
        check(what, fabs(db[0]) < 0.5 && db[1] < -5 && db[1] > -11 && db[2] < -22);
    }
}

static void chorus_levels(void)
{
    int32_t b[CTL], d[CTL], b0[CTL], d0[CTL], peak = 0, gain_lo = 1 << 30, gain_hi = 0, skew = 0, off = 0;
    uint32_t i, j, r = 12345;
    char what[200];
    const int32_t *side;
    memset(&CHO, 0, sizeof CHO);
    for (i = 0; i < FS / CTL; i++) {                    /* a steady level: dry + wet, nothing at the side */
        for (j = 0; j < CTL; j++) b[j] = 100000;
        side = jcho_run(&CHO, 1, b, 0, CTL, 1, 32768, 32768, 0);
        if (i > 32u)
            for (j = 0; j < CTL; j++) {
                gain_lo = b[j] < gain_lo ? b[j] : gain_lo;
                gain_hi = b[j] > gain_hi ? b[j] : gain_hi;
                skew = abs(side[j]) > skew ? abs(side[j]) : skew;
            }
    }
    snprintf(what, sizeof what, "chorus: dry 0.647 + wet 0.943 of a steady 100000: %d .. %d, the side at most %d", gain_lo,
             gain_hi, skew);
    check(what, gain_lo > 158800 && gain_hi < 159200 && skew <= 4);
    for (uint32_t mode = 1; mode <= 3u; mode++)          /* the largest sum there can be, at every pace */
        for (uint32_t pace = 1; pace < 400u; pace += pace < 8u ? 1u : 37u) {
            memset(&CHO, 0, sizeof CHO);
            for (i = 0; i < FS / 8u / CTL; i++) {
                for (j = 0; j < CTL; j++) {
                    r = r * 1664525u + 1013904223u;
                    b[j] = (pace == 1u ? r >> 31 : ((i * CTL + j) / pace) & 1u) ? JCHO_MAX : -JCHO_MAX;
                }
                side = jcho_run(&CHO, mode, b, 0, CTL, 1, 32768, 32768, 0);
                for (j = 0; j < CTL; j++) {
                    peak = abs(b[j] + side[j]) > peak ? abs(b[j] + side[j]) : peak;
                    peak = abs(b[j] - side[j]) > peak ? abs(b[j] - side[j]) : peak;
                }
            }
        }
    snprintf(what, sizeof what, "chorus: bounded for the largest sum (%d in, %d out on a side)", JCHO_MAX, peak);
    check(what, peak > JCHO_MAX && peak < JCHO_MAX * 5 / 2);
    memset(&CHO, 0, sizeof CHO);                         /* SPREAD: 2 d - b, the dry's side, is the dry's at its share */
    for (i = 0; i < 200u; i++) {
        for (j = 0; j < CTL; j++) {
            r = r * 1664525u + 1013904223u;
            b0[j] = b[j] = (int32_t)(r >> 14) - 131072;
            r = r * 1664525u + 1013904223u;
            d0[j] = d[j] = (int32_t)(r >> 14) - 131072;
        }
        jcho_run(&CHO, 1, b, d, CTL, 1, 32768, 32768, 0);
        for (j = 0; j < CTL; j++) {
            int32_t e = abs(2 * d[j] - b[j] - mulq16(2 * d0[j] - b0[j], JCHO_DRY));
            off = e > off ? e : off;
        }
    }
    snprintf(what, sizeof what, "chorus: with SPREAD the dry's voices keep their places (off by %d at most)", off);
    check(what, off <= 1);
}

/* one mixed block (mix_l, mix_r: before MASTER, its DC blocker and limiter); the largest step and peak of either side */
static int32_t PREV[2];
static int cho_mix(int32_t *step, int32_t *peak, int *wide)
{
    static int32_t o[2 * CTL];
    int any = 0;
    mix_block(o, CTL);
    for (uint32_t j = 0; j < CTL; j++) {
        int32_t a = abs(mix_l[j] - PREV[0]), c = abs(mix_r[j] - PREV[1]);
        PREV[0] = mix_l[j];
        PREV[1] = mix_r[j];
        a = a > c ? a : c;
        if (step) *step = a > *step ? a : *step;
        if (peak) *peak = abs(mix_l[j]) > *peak ? abs(mix_l[j]) : *peak;
        if (wide) *wide |= mix_l[j] != mix_r[j];
        any |= mix_l[j] | mix_r[j];
    }
    return any != 0;
}
static uint32_t cho_active(void)
{
    uint32_t act = 0;
    for (uint32_t j = 0; j < NVOICE; j++) act += trk[0].v[j].active != 0;
    return act;
}

static void chorus_mix(void)
{
    static const int16_t E[8] = {2, 0, 0, 0, 30, 20, 0, 1};
    static const uint8_t SEQ[9] = {0, 1, 0, 2, 1, 3, 2, 3, 0};
    int32_t steady = 0, at = 0, off, peak;
    uint32_t i, k, ring = 0, ok;
    int wide[4], quiet = 0, back = 0;
    char what[200];
    for (uint32_t mode = 0; mode < 4u; mode++) {
        setup(E, 1, 0);
        trk[0].p[P_JCHO] = (int16_t)mode;
        trk_note_on(&trk[0], 45, 100);
        wide[mode] = 0;
        cho_mix(0, 0, &wide[mode]);
        if (mode == 2u)
            check("chorus: out of silence it is there at once", juno_part(0)->cho.mode == 2u &&
                  juno_part(0)->cho.g == 32768);
        for (i = 0; i < FS / CTL; i++) cho_mix(0, 0, &wide[mode]);
        if (!mode)
            check("chorus OFF: nothing of it runs", !juno_part(0)->cho.mode && !juno_part(0)->cho.tail &&
                  !juno_part(0)->cho.w && !juno_part(0)->cho.ph);
    }
    check("the mix: OFF is mono, I and II are stereo, I+II is mono", !wide[0] && wide[1] && wide[2] && !wide[3]);

    setup(E, 1, 0);                                      /* changes of mode under a held note */
    trk_note_on(&trk[0], 45, 100);
    for (k = 0; k < NELEM(SEQ); k++) {
        trk[0].p[P_JCHO] = SEQ[k];
        for (i = 0; i < FS / 2u / CTL; i++)
            cho_mix(i >= FS / 4u / CTL ? &steady : k && i < 64u ? &at : 0, 0, 0);
        if (juno_part(0)->cho.mode != SEQ[k]) at = 1 << 30;
    }
    snprintf(what, sizeof what, "chorus: no click from a change of mode (largest step %d, %d steady), each mode reached", at,
             steady);
    check(what, at <= steady * 3 / 2 + 8);

    setup(E, 1, 1);                                      /* a GATE voice shuts at once: the line rings out */
    trk[0].p[P_E4] = 40;
    trk[0].p[P_JCHO] = 1;
    trk_note_on(&trk[0], 45, 100);
    for (i = steady = off = 0; i < FS / 2u / CTL; i++) cho_mix(i > FS / 4u / CTL ? &steady : 0, 0, 0);
    trk_note_off(&trk[0], 45);
    for (i = 0; i < 64u; i++) {
        int any = cho_mix(&off, 0, 0);
        if (cho_active()) continue;
        if (any) { ring++; back |= quiet; } else quiet = 1;
    }
    for (i = 0, ok = 1; i < JCHO_LEN; i++) ok &= !juno_part(0)->cho.line[i];
    snprintf(what, sizeof what, "chorus: rings out for %u blocks, then exact silence, all cleared (step %d, %d steady)", ring,
             off, steady);
    check(what, ring >= 3u && ring <= JCHO_TAIL + 1u && quiet && !back && ok && !juno_part(0)->cho.tail &&
                off <= steady * 3 / 2 + 8);

    for (uint32_t alone = 0; alone < 2u; alone++) {      /* an engine switch: under a voice, and under the tail alone */
        uint32_t range = 9, fading = 0;
        setup(E, 1, (int)alone);
        trk[0].p[P_JCHO] = 1;
        trk_note_on(&trk[0], 45, 100);
        for (i = steady = peak = off = 0; i < FS / 2u / CTL; i++) cho_mix(i > FS / 4u / CTL ? &steady : 0, &peak, 0);
        if (alone) {
            trk_note_off(&trk[0], 45);
            for (i = 0; i < 8u && cho_active(); i++) cho_mix(0, 0, 0);
        }
        trk[0].eng_req = 3;                              /* SID, its values written at once, as the UI does */
        for (k = 0; k < 8u; k++) trk[0].p[P_E0 + k] = ENG_SID.edit[k].def;
        trk[0].p[P_JRANGE] = trk[0].p[P_JVCA] = trk[0].p[P_JCHO] = 0;
        for (i = 0; i < 16u; i++) {
            cho_mix(&off, 0, 0);
            if (trk[0].engine == ENGI_JUNO && trk[0].xf_on) { fading++; range = juno_part(0)->range; }
        }
        snprintf(what, sizeof what, "engine switch %s: faded over %u blocks at JUNO's own RANGE (step %d, %d steady)",
                 alone ? "while the chorus rings out alone" : "under a voice with chorus", fading, off, steady);
        check(what, fading == XF_BLOCKS && range == 1u && trk[0].engine == 3 && !PREV[0] && !PREV[1] &&
                    off <= steady + peak / 50 + 8);
    }
}

int main(void)
{
    chorus_taps();
    chorus_levels();
    chorus_mix();
    pitch();
    dc_and_bounds();
    resonance();
    hpf_and_key();
    retrigger();
    gate();
    voices();
    presets();
    batch_parity();
    if (bad) printf("juno: %d check(s) FAILED\n", bad);
    else printf("juno: all checks ok\n");
    return bad != 0;
}

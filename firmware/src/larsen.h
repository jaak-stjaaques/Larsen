/* SPDX-License-Identifier: GPL-3.0-only */
/* LARSEN's sound: a no-input mixing desk. Everything here runs in the audio interrupt (or is set up for it by the main
 * loop). There is no oscillator anywhere: every sound is the desk howling into itself.
 *
 *   THE CHANNELS  three, each a loop: its input, a sharp EQ band (the pitch), a fader (the loop gain), a saturator,
 *                 out, and back into an input: at once (TIGHT), or LOOP whole waves of the note later (it growls).
 *                 Above THE EDGE (a loop gain of 1) the channel howls at the band's pitch; below it, it rings out and
 *                 falls silent.
 *   THE NOISE     what starts it: a hiss far under hearing, as a real desk has, and a STRIKE (a short ping at the
 *                 note's pitch, so the right note wins) on every key.
 *   ROUTING       where each channel's input comes from: itself, the others, a ring through all three (ALGORITHM).
 *   TAME / WILD   TAME: a slow gain rider inside each loop holds the howl just under the saturator: a clean, steady
 *                 tone. WILD: no rider, and the saturator turns hard and lopsided: the howl clips, growls and jumps.
 *   THE KEYS      a key moves a channel's band to its note and opens its fader (ENV: ATTACK, RELEASE, FLOOR).
 *   THE ECHO      an aux send to a tempo echo, and its RETURN back into the inputs: a second, slower loop.
 *   THE LIMITER   after everything: a DC blocker, a peak limiter, a soft ceiling. The ears and the speaker are safe
 *                 whatever the loops do.
 *
 * Every number is an integer (no FPU): pitches in 1/256 semitone (Q8), levels Q15 (32768 = 1.0), gains Q14.
 * The control rate is a block of 16 frames; the loops run at the full 44.1 kHz. */
#include "larsen_tables.h"

#define SUB 16u
#define Q15 32767
#define NCH 3u
#define G_ONE 16384                             /* a loop gain of 1.0 (Q14): THE EDGE */
#define AGC_T 14000                             /* TAME holds a howl at about this peak (0.43) */
#define ECHO_N 65536u                           /* 1.49 s */
#define DL_N 4096u                              /* a channel's loop memory: up to 93 ms */

#ifdef DINGHY_HOST
#define POOL
#else
#define POOL __attribute__((section(".pool")))
#endif

static inline int32_t sinq(uint32_t ph)         /* 2^32 a cycle -> -32767..32767 */
{
    uint32_t i = ph >> 22, f = (ph >> 6) & 0xFFFFu;
    int32_t a = sine1k[i], b = sine1k[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 16);
}
static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int32_t mul15(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 15); }
static inline int32_t softq(int32_t v)          /* tanh-like, Q15 in (+-4.0 = +-131072) -> Q15 out (+-32767) */
{
    v = clampi(v, -131072, 131071) + 131072;
    uint32_t i = (uint32_t)v >> 8, f = (uint32_t)v & 255u;
    int32_t a = soft_tab[i], b = soft_tab[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 8);
}
static uint32_t rnd_next(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 16; }   /* 0..65535 */
static uint32_t isqrt32(uint32_t v)
{
    uint32_t r = 0, b = 1u << 30;
    while (b > v) b >>= 2;
    while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return r;
}

static uint32_t pitch_inc(int32_t p)            /* a pitch (Q8 semitones) -> the phase step a 44.1 kHz frame */
{
    p = clampi(p, 0, 135 * 256);
    uint32_t oct = (uint32_t)p / 3072u, r = (uint32_t)p - oct * 3072u, i = r >> 2, f = r & 3u;
    uint32_t a = exp2_q30[i], ratio = a + (((exp2_q30[i + 1u] - a) * f) >> 2);
    return (uint32_t)(((uint64_t)INC_NOTE0 * ratio) >> 30) << oct;
}
static uint32_t pitch_hz_q8(int32_t p)          /* a pitch -> Hz (Q8) */
{
    p = clampi(p, 0, 127 * 256 + 255);
    uint32_t n = (uint32_t)p >> 8, f = (uint32_t)p & 255u;
    return (uint32_t)(((uint64_t)hz_q8[n] * exp2_q30[f >> 2]) >> 30);
}
static int32_t g_at(int32_t p)                  /* a pitch -> the EQ band's g (Q16) */
{
    p = clampi(p, 0, 128 * 256 - 1);
    uint32_t i = (uint32_t)p >> 6, f = (uint32_t)p & 63u;
    int32_t a = (int32_t)g_q16[i], b = (int32_t)g_q16[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 6);
}

/* ============================================================================ the main loop's settings (published) */
enum { R_SOLO, R_PAIR, R_CHAIN, R_CROSS, R_RING, R_ALL, ROUTES };
static const char *const route_names[ROUTES] = {"SOLO", "PAIR", "CHAIN", "CROSS", "RING", "ALL"};
/* route_w[r][to][from]: how much of channel FROM's loop arrives at channel TO's input (Q15) */
static const int16_t route_w[ROUTES][NCH][NCH] = {
    {{32767, 0, 0}, {0, 32767, 0}, {0, 0, 32767}},                 /* SOLO: three loops of their own */
    {{32767, 16384, 0}, {16384, 32767, 0}, {0, 0, 32767}},         /* PAIR: 1 and 2 fight, 3 alone */
    {{32767, 0, 0}, {16384, 32767, 0}, {0, 16384, 32767}},         /* CHAIN: 1 pulls 2, 2 pulls 3 */
    {{0, 32767, 0}, {32767, 0, 0}, {0, 0, 32767}},                 /* CROSS: 1 and 2 feed each other only */
    {{9830, 0, 32767}, {32767, 9830, 0}, {0, 32767, 9830}},        /* RING: 1 > 2 > 3 > 1: it howls where they agree */
    {{32767, 11469, 11469}, {11469, 32767, 11469}, {11469, 11469, 32767}},   /* ALL: everything into everything */
};

enum { K_POLY, K_ALL, K_SELECTED, KEYS_MODES };
static const char *const keys_names[KEYS_MODES] = {"POLY", "ALL", "SELECTED"};
enum { SP_UNISON, SP_OCTAVES, SP_FIFTHS, SP_MAJOR, SP_MINOR, SP_CLUSTER, SPREADS };
static const char *const spread_names[SPREADS] = {"UNISON", "OCTAVES", "FIFTHS", "MAJOR", "MINOR", "CLUSTER"};
static const int16_t spread_q8[SPREADS][NCH] = {
    {0, 8, -8}, {0, 3072, -3072}, {0, 1792, 3072}, {0, 1024, 1792}, {0, 768, 1792}, {0, 256, 512},
};

enum { LT_PITCH, LT_FEEDBACK, LT_SHARP, LT_LOOP, LT_COLOR, LT_ECHO, LFO_TARGETS };
static const char *const lfo_target_names[LFO_TARGETS] = {"PITCH", "FEEDBACK", "SHARPNESS", "LOOP", "COLOR", "RETURN"};
enum { LS_SINE, LS_TRIANGLE, LS_SQUARE, LS_RANDOM, LFO_SHAPES };
static const char *const lfo_shape_names[LFO_SHAPES] = {"SINE", "TRIANGLE", "SQUARE", "RANDOM"};

static volatile int32_t ch_fader_q14[NCH] = {G_ONE, G_ONE, G_ONE};   /* the fader: the loop gain at the top */
static volatile int32_t ch_k_q16[NCH] = {6554, 6554, 6554};           /* the band's damping, 1/Q */
static volatile int32_t ch_loop_n[NCH];                               /* LOOP: whole waves of the note in the loop */
static volatile int32_t ch_color_q15[NCH];                            /* COLOR: the flat part of the EQ */
static volatile int32_t tame_q15 = 16384, wild_q15;                   /* TAME / WILD (one knob, both halves) */
static volatile uint32_t route = R_SOLO, keys_mode = K_POLY, spread = SP_UNISON, sel_ch;
static volatile int32_t glide_q8 = 0;                                 /* a pitch step a block (0: a jump) */
static volatile int32_t atk_step = 4000, rel_step = 40, floor_q15, strike_q15 = 9000;
static volatile int32_t level_q15 = 26000;
static volatile uint32_t lfo_inc, lfo_on_now;
static volatile int32_t lfo_depth_q15, lfo_target, lfo_shape;
static volatile int32_t echo_len = 22050, echo_fb_q15, echo_mix_q15, echo_ret_q15;
static volatile uint32_t hold_on;                                     /* HOLD: the keys let go, the channels stay */
static volatile uint32_t fx_bpm = 120;

/* for the screen */
static volatile int32_t ch_lev_pub[NCH];        /* each channel's level (peak, Q15) */
static volatile int32_t ch_gain_pub[NCH];       /* each channel's loop gain now (Q14, G_ONE = the edge) */
static volatile uint32_t ch_period_pub[NCH];    /* the howl's period, samples Q8 (0: no clear pitch) */
static volatile int32_t ch_target_pub[NCH];     /* the pitch the band is asked for (Q8) */
static volatile uint32_t ch_gate_pub;           /* the channels a key holds open (bits) */
static volatile int32_t out_lev_pub, lim_pub;   /* the output's level, the limiter's pull (Q15 gain) */
static volatile uint32_t lfo_ph_pub;
static volatile int32_t echo_lev_pub;

/* ======================================================================================= the notes (queue) */
enum { EV_OFF, EV_ON, EV_ALL_OFF, EV_PITCH, EV_KICK };
typedef struct { uint8_t type, note; int16_t pitch; } nev_t;   /* pitch Q8 (the scale already in it) */
#define NQ 64u
static nev_t nq[NQ];
static volatile uint32_t nq_w, nq_r;
static void ev_send(uint8_t type, uint8_t note, int32_t pitch)   /* (the main loop) */
{
    if (nq_w - nq_r >= NQ) return;
    nev_t e = {type, note, (int16_t)pitch};
    nq[nq_w % NQ] = e;
    nq_w++;
}
static void note_send(uint8_t on, uint8_t note, int32_t pitch, int32_t vel)   /* (sinefx's name: on 2 = all off) */
{
    (void)vel;
    ev_send(on == 2u ? EV_ALL_OFF : on ? EV_ON : EV_OFF, note, pitch);
}

/* ============================================================================================== the channels */
typedef struct {
    int32_t pitch, target;                      /* Q8: where the band is, where it glides to */
    int32_t s1, s2;                             /* the band's state */
    int32_t dcs;                                /* the loop's DC blocker */
    int32_t env;                                /* Q15: how open the key holds the fader */
    int32_t agc_lev, agc_q14;                   /* TAME's rider */
    int32_t lev;                                /* the level (the screen) */
    uint32_t strike_ph, strike_inc;
    int32_t strike_env;                         /* Q15, falls away in ~25 ms */
    uint8_t gate, note, pend_off, pad;
    uint32_t age;
    /* the pitch reading: upward zero crossings of the band's low-pass */
    int32_t lp_prev, lp_lev;
    uint8_t armed;
    uint32_t cross_first, cross_last, cross_n;
} chan_t;
static chan_t ch[NCH];
static int16_t dl[NCH][DL_N] POOL;              /* the loops' memories */
static uint32_t dl_w;
static int16_t echo_buf[ECHO_N] POOL;
static uint32_t echo_w;
static uint32_t frame_n;                        /* frames since power-on (the pitch reading's clock) */
static uint32_t noise_s = 0x1234567u, kick_left;
static uint8_t stack[16], stack_n;              /* ALL and SELECTED: the keys held, the newest last */

static void ch_strike(chan_t *c)
{
    c->strike_inc = pitch_inc(c->target);
    c->strike_env = strike_q15;
}

static void ch_open(uint32_t i, uint8_t note, int32_t pitch)
{
    static uint32_t age;
    chan_t *c = &ch[i];
    c->target = clampi(pitch, 12 * 256, 116 * 256);
    if (!glide_q8 || !c->gate) c->pitch = c->target;   /* (a closed channel jumps; an open one glides) */
    c->note = note;
    c->gate = 1;
    c->pend_off = 0;
    c->age = ++age;
    ch_strike(c);
}

static void ch_close(uint32_t i)
{
    if (hold_on) ch[i].pend_off = 1; else ch[i].gate = 0;
}

static void stack_remove(uint8_t note)
{
    for (uint8_t i = 0; i < stack_n; i++)
        if (stack[i] == note) { for (uint8_t j = i; j + 1u < stack_n; j++) stack[j] = stack[j + 1u]; stack_n--; return; }
}

static int16_t stack_pitch[128];                /* (each held note's pitch, by note) */

static void mono_to(uint8_t note, int32_t pitch)   /* ALL, SELECTED: the channels move to a note */
{
    if (keys_mode == K_SELECTED) { ch_open(sel_ch % NCH, note, pitch); return; }
    for (uint32_t i = 0; i < NCH; i++) ch_open(i, note, pitch + spread_q8[spread % SPREADS][i]);
}

static void chan_note_on(uint8_t note, int32_t pitch)
{
    note &= 127u;
    if (keys_mode == K_POLY) {
        uint32_t pick = NCH;
        for (uint32_t i = 0; i < NCH; i++) if (ch[i].gate && ch[i].note == note) pick = i;
        if (pick == NCH) for (uint32_t i = 0; i < NCH; i++) if (!ch[i].gate && (pick == NCH || ch[i].age < ch[pick].age)) pick = i;
        if (pick == NCH) { pick = 0; for (uint32_t i = 1; i < NCH; i++) if (ch[i].age < ch[pick].age) pick = i; }
        ch_open(pick, note, pitch);
        return;
    }
    stack_remove(note);
    if (stack_n < 16u) stack[stack_n++] = note;
    stack_pitch[note] = (int16_t)pitch;
    mono_to(note, pitch);
}

static void chan_note_off(uint8_t note)
{
    note &= 127u;
    if (keys_mode == K_POLY) {
        for (uint32_t i = 0; i < NCH; i++) if (ch[i].gate && ch[i].note == note) ch_close(i);
        return;
    }
    uint8_t was_top = stack_n && stack[stack_n - 1u] == note;
    stack_remove(note);
    if (!was_top) return;
    if (stack_n) { uint8_t n = stack[stack_n - 1u]; mono_to(n, stack_pitch[n]); return; }
    for (uint32_t i = 0; i < NCH; i++) if (ch[i].gate) ch_close(i);
}

static void chan_all_off(void)
{
    stack_n = 0;
    for (uint32_t i = 0; i < NCH; i++) { ch[i].gate = 0; ch[i].pend_off = 0; }
}

/* (the ARP and the SEQ call these, as they called SINEFX's voices) */
static void voice_on(uint8_t note, int32_t pitch, int32_t vel) { (void)vel; chan_note_on(note, pitch); }
static void voice_off(uint8_t note) { chan_note_off(note); }

/* ---- the ARP (in the ISR: on the clock's ticks while it runs, else on its own grid at the tempo) */
enum { AP_UP, AP_DOWN, AP_UPDOWN, AP_RANDOM, AP_ORDER, ARP_PATTERNS };
static const char *const arp_pattern_names[ARP_PATTERNS] = {"UP", "DOWN", "UP DOWN", "RANDOM", "AS PLAYED"};
static const uint8_t arp_div[] = {24, 16, 12, 8, 6, 4, 3};      /* ticks of 24 a quarter */
static const char *const arp_rate_names[] = {"1/4", "1/4 T", "1/8", "1/8 T", "1/16", "1/16 T", "1/32"};
#define ARP_RATES (sizeof arp_div)
#define HELD_MAX 16u
static struct { uint8_t note[HELD_MAX]; int16_t pitch[HELD_MAX]; uint8_t n; } held_pub;   /* as played (main loop) */
static volatile uint32_t held_seq;
static volatile uint32_t arp_on, arp_pattern, arp_rate = 4, arp_octaves = 1, arp_gate_q8 = 128;
static uint32_t arp_pos, arp_rnd = 0x2545F491u, arp_grid, arp_last_clk = ~0u, arp_gate_left;
static uint8_t arp_note_on, arp_sounding;
static volatile int32_t arp_step_pub = -1;

static void arp_fire(void)
{
    uint8_t n = held_pub.n;
    if (arp_note_on) { voice_off(arp_sounding); arp_note_on = 0; }
    if (!n) return;
    uint8_t idx[HELD_MAX];                      /* the held notes, low to high (or as played) */
    for (uint8_t i = 0; i < n; i++) idx[i] = i;
    if (arp_pattern != AP_ORDER)
        for (uint8_t i = 1; i < n; i++) { uint8_t t = idx[i]; int8_t j = (int8_t)i - 1;
            while (j >= 0 && held_pub.pitch[idx[j]] > held_pub.pitch[t]) { idx[j + 1] = idx[j]; j--; } idx[j + 1] = t; }
    uint32_t oct = arp_octaves ? arp_octaves : 1u, len = n * oct, i;
    switch (arp_pattern) {
    case AP_DOWN: i = len - 1u - arp_pos % len; break;
    case AP_UPDOWN: { uint32_t per = len > 1u ? 2u * len - 2u : 1u, p = arp_pos % per; i = p < len ? p : per - p; break; }
    case AP_RANDOM: i = rnd_next(&arp_rnd) % len; break;
    default: i = arp_pos % len; break;
    }
    arp_pos++;
    uint8_t k = idx[i % n];
    int32_t pitch = held_pub.pitch[k] + (int32_t)(i / n) * 3072;
    arp_sounding = (uint8_t)clampi(held_pub.note[k] + (int32_t)(i / n) * 12, 0, 127);
    voice_on(arp_sounding, pitch, 0);
    arp_note_on = 1;
    arp_step_pub = (int32_t)i;
}

/* ---- the SEQ: 32 steps, a note each (0 = a rest), played while the transport runs */
#define SEQ_MAX 32u
static struct { uint8_t note[SEQ_MAX]; uint8_t n; } seq;   /* (the main loop writes; the ISR reads) */
static volatile uint32_t seq_rate = 4, seq_gate_q8 = 160;
static volatile int32_t seq_step_pub = -1;
static uint8_t seq_note_on, seq_sounding;
static uint32_t seq_gate_left, seq_last_step = ~0u;
static int32_t seq_pitch_of(uint8_t note);      /* (the scale: dinghy.c) */

static void seq_arp_block(uint32_t n)
{
    uint32_t bpm = fx_bpm ? fx_bpm : 120u;
    uint32_t step_frames = 110250u * arp_div[arp_rate % ARP_RATES] / bpm;   /* 44100 x 60 / 24 / bpm x ticks */
    uint8_t tick = 0;
    if (clk_run) {
        uint32_t t = clk_tick / arp_div[arp_rate % ARP_RATES];
        if (t != arp_last_clk) { arp_last_clk = t; tick = 1; arp_grid = 0; } else arp_grid += n;
    } else {
        arp_last_clk = ~0u;
        arp_grid += n;
        if (arp_grid >= step_frames) { arp_grid -= step_frames; if (arp_grid >= step_frames) arp_grid = 0; tick = 1; }
    }
    static uint8_t had_notes;
    uint8_t notes = held_pub.n != 0 && arp_on;
    if (notes && !had_notes) { arp_pos = 0; arp_fire(); arp_gate_left = step_frames * arp_gate_q8 >> 8; tick = 0; }
    if (!notes && had_notes && arp_note_on) { voice_off(arp_sounding); arp_note_on = 0; arp_step_pub = -1; }
    had_notes = notes;
    if (notes && tick) { arp_fire(); arp_gate_left = step_frames * arp_gate_q8 >> 8; }
    if (arp_note_on) { if (arp_gate_left > n) arp_gate_left -= n; else { voice_off(arp_sounding); arp_note_on = 0; } }

    /* the SEQ */
    if (clk_run && seq.n) {
        uint32_t per = arp_div[seq_rate % ARP_RATES], abs = clk_tick / per, s = abs % seq.n;
        if (abs != seq_last_step) {
            seq_last_step = abs;
            if (seq_note_on) { voice_off(seq_sounding); seq_note_on = 0; }
            seq_step_pub = (int32_t)s;
            if (seq.note[s]) {
                seq_sounding = seq.note[s];
                voice_on(seq_sounding, seq_pitch_of(seq_sounding), 0);
                seq_note_on = 1;
                seq_gate_left = 110250u * per / bpm * seq_gate_q8 >> 8;
            }
        }
        if (seq_note_on) { if (seq_gate_left > n) seq_gate_left -= n; else { voice_off(seq_sounding); seq_note_on = 0; } }
    } else {
        if (seq_note_on) { voice_off(seq_sounding); seq_note_on = 0; }
        seq_step_pub = -1;
        seq_last_step = ~0u;
    }
}

/* ============================================================================================== the LFO */
static uint32_t lfo_ph, lfo_rnd = 0x1234567u;
static int32_t lfo_hold[NCH], lfo_prev_half[NCH];
static int32_t lfo_value(uint32_t ph, uint32_t i)   /* -32767 .. 32767 */
{
    switch (lfo_shape) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM:
        if ((int32_t)(ph >> 31) != lfo_prev_half[i]) { lfo_prev_half[i] = (int32_t)(ph >> 31); lfo_hold[i] = (int32_t)rnd_next(&lfo_rnd) - 32768; }
        return lfo_hold[i];
    default: return sinq(ph);
    }
}

/* ================================================================================================ the block */
static inline int32_t dl_read(uint32_t i, int32_t d_q8)   /* d >= 1 sample back */
{
    uint32_t di = (uint32_t)d_q8 >> 8;
    int32_t fr = d_q8 & 255;
    int32_t a = dl[i][(dl_w - di) & (DL_N - 1u)], b = dl[i][(dl_w - di - 1u) & (DL_N - 1u)];
    return a + (((b - a) * fr) >> 8);
}

static int32_t out_dc, lim_env, echo_lp;
static int32_t echo_back;                       /* the echo's RETURN, into the inputs (the sample before) */

static void larsen_block(int32_t *out, uint32_t frames)
{
    /* ---- the events from the main loop */
    while (nq_r != nq_w) {
        nev_t e = nq[nq_r % NQ];
        nq_r++;
        switch (e.type) {
        case EV_ON: chan_note_on(e.note, e.pitch); break;
        case EV_OFF: chan_note_off(e.note); break;
        case EV_ALL_OFF: chan_all_off(); break;
        case EV_PITCH: {                        /* a channel's PITCH knob: the band moves there */
            chan_t *c = &ch[e.note % NCH];
            c->target = clampi(e.pitch, 12 * 256, 116 * 256);
            if (!glide_q8) c->pitch = c->target;
            break;
        }
        default: kick_left = 260u; break;       /* KICK: 6 ms of noise into every input */
        }
    }
    static uint32_t hold_was;
    if (hold_was && !hold_on) for (uint32_t i = 0; i < NCH; i++) if (ch[i].pend_off) { ch[i].gate = 0; ch[i].pend_off = 0; }
    hold_was = hold_on;

    const int16_t (*w)[NCH] = route_w[route % ROUTES];
    for (uint32_t b = 0; b < frames; b += SUB) {
        uint32_t n = frames - b < SUB ? frames - b : SUB;
        seq_arp_block(n);

        /* ---- the LFO, the keys' envelopes, each channel's numbers for this block */
        lfo_ph += lfo_inc * n;
        lfo_ph_pub = lfo_ph;
        int32_t g[NCH], kk[NCH], inv[NCH], gain[NCH], dly[NCH], col[NCH], agc[NCH];
        int32_t ret = echo_ret_q15;
        uint32_t gates = 0;
        for (uint32_t i = 0; i < NCH; i++) {
            chan_t *c = &ch[i];
            int32_t lfo = lfo_on_now ? mul15(lfo_value(lfo_ph + i * 0x55555555u, i), lfo_depth_q15) : 0;
            if (c->gate) { gates |= 1u << i; c->env += atk_step; if (c->env > Q15) c->env = Q15; }
            else { c->env -= rel_step; if (c->env < 0) c->env = 0; }
            if (c->pitch != c->target) {
                int32_t d = c->target - c->pitch, s = glide_q8;
                c->pitch = !s || (d > 0 ? d : -d) <= s ? c->target : c->pitch + (d > 0 ? s : -s);
            }
            int32_t k = ch_k_q16[i], cl = ch_color_q15[i], p = c->pitch, nl = ch_loop_n[i];
            int32_t fader = ch_fader_q14[i], rest = (int32_t)(((int64_t)fader * floor_q15) >> 15);
            int32_t gn = rest + (int32_t)(((int64_t)(fader - rest) * c->env) >> 15);
            switch (lfo_target) {
            case LT_PITCH: p += (lfo * 1792) >> 15; break;   /* (up to 7 semitones) */
            case LT_FEEDBACK: gn += (lfo * 4096) >> 15; break;
            case LT_SHARP: k += (int32_t)(((int64_t)k * lfo * 3) >> 17); break;
            case LT_LOOP: break;                /* (below: the loop's length itself) */
            case LT_COLOR: cl += lfo >> 1; break;
            default: ret += lfo >> 1; break;
            }
            k = clampi(k, 600, 52000);
            /* the loop: one sample (TIGHT), or LOOP whole waves of the note (in tune: the howl's own period, again
             * and again; the LFO pulls it off that and back) */
            uint32_t hz8 = pitch_hz_q8(p), hz = hz8 >> 8;
            int32_t per = (int32_t)(2890137600u / (hz8 ? hz8 : 1u)), dmax = (int32_t)(DL_N - 4u) * 256;   /* Q8 */
            int32_t d = 256;
            if (nl) { while (nl > 1 && nl * per > dmax) nl--; d = nl * per; }
            if (lfo_target == LT_LOOP) d += nl ? (int32_t)(((int64_t)d * lfo * 3) >> 18) : (lfo > 0 ? lfo >> 3 : 0);
            d = clampi(d, 256, dmax);
            /* TIGHT: the band leans a little sharp, as the one sample pulls the howl flat by about f k / 2 pi; and a
             * little flat for the DC blocker's lead (27 Hz / f) */
            if (!nl && lfo_target != LT_LOOP) p += (int32_t)(((uint64_t)hz * (uint32_t)d * (uint32_t)k * 20689u) >> 40);
            p -= (int32_t)(((uint32_t)k * 935u >> 10) / (hz ? hz : 1u));   /* (and the DC blocker pushes it sharp) */
            int32_t gg = g_at(p);
            g[i] = gg;
            kk[i] = k;
            int64_t D = 65536 + (((int64_t)k * gg) >> 16) + (((int64_t)gg * gg) >> 16);
            inv[i] = (int32_t)(0xFFFFFFFFu / (uint32_t)(D > 0x7FFFFFFF ? 0x7FFFFFFF : D));
            gain[i] = clampi(gn, 0, 2 * G_ONE);
            dly[i] = d;
            col[i] = clampi(cl, 0, Q15);
            /* TAME's rider: hold the howl at AGC_T (measured before the saturator, last block) */
            int32_t want = c->agc_lev > AGC_T ? (int32_t)((uint32_t)AGC_T * 16384u / (uint32_t)c->agc_lev) : 16384;
            int32_t to = 16384 - (int32_t)(((int64_t)(16384 - want) * tame_q15) >> 15);
            c->agc_q14 += (to - c->agc_q14) >> 2;
            agc[i] = c->agc_q14;
            ch_gain_pub[i] = gain[i];
            ch_target_pub[i] = c->target;
        }
        ch_gate_pub = gates;
        ret = clampi(ret, 0, Q15);
        int32_t wild = wild_q15, bias = (wild * 3000) >> 15;
        int32_t echo_fb = echo_fb_q15, echo_mix = echo_mix_q15, elen = clampi(echo_len, 64, (int32_t)ECHO_N - 4);
        int32_t peak[NCH] = {0, 0, 0}, opeak[NCH] = {0, 0, 0}, lpk[NCH] = {0, 0, 0};

        for (uint32_t s = 0; s < n; s++) {
            int32_t y[NCH], hiss[NCH];
            int32_t kick = 0;
            if (kick_left) { kick_left--; kick = ((int32_t)rnd_next(&noise_s) - 32768) >> 1; }
            for (uint32_t i = 0; i < NCH; i++) hiss[i] = ((int32_t)rnd_next(&noise_s) - 32768) >> 13;   /* (+-4: -78 dB) */
            /* every input from the loops' memories (each the sample before, or LOOP before that) */
            int32_t back[NCH];
            for (uint32_t j = 0; j < NCH; j++) back[j] = dl_read(j, dly[j]);
            for (uint32_t i = 0; i < NCH; i++) {
                chan_t *c = &ch[i];
                int32_t x = ((back[0] * w[i][0]) >> 15) + ((back[1] * w[i][1]) >> 15) + ((back[2] * w[i][2]) >> 15);
                x += hiss[i] + kick + ((echo_back * ret) >> 15);
                if (c->strike_env) {
                    c->strike_ph += c->strike_inc;
                    x += (sinq(c->strike_ph) * c->strike_env) >> 15;
                }
                x = clampi(x, -98304, 98303);
                c->dcs += (x - c->dcs) >> 8;    /* (the loop's DC blocker, ~27 Hz) */
                x -= c->dcs;
                /* the EQ band: a state-variable filter (TPT); its band-pass made 1.0 at the pitch */
                int32_t gg = g[i], k = kk[i];
                int32_t hp = (int32_t)(((int64_t)(x - (int32_t)(((int64_t)(k + gg) * c->s1) >> 16) - c->s2) * inv[i]) >> 16);
                int32_t ghp = (int32_t)(((int64_t)gg * hp) >> 16), bp = ghp + c->s1;
                int32_t gbp = (int32_t)(((int64_t)gg * bp) >> 16), lp = gbp + c->s2;
                c->s1 = clampi(ghp + bp, -3000000, 3000000);
                c->s2 = clampi(gbp + lp, -3000000, 3000000);
                int32_t bpn = (int32_t)(((int64_t)bp * k) >> 16);
                int32_t v = bpn + ((clampi(x - bpn, -131071, 131071) >> 2) * col[i] >> 13);
                /* the fader and TAME's rider, in one (the rider measures what the fader alone would give) */
                v = (int32_t)(((int64_t)v * gain[i]) >> 14);
                int32_t av = v < 0 ? -v : v;
                if (av > peak[i]) peak[i] = av;
                v = (int32_t)(((int64_t)v * agc[i]) >> 14);
                /* the saturator: soft, or (WILD) hard and lopsided */
                v = clampi(v, -131072, 131071);
                int32_t sv = softq(v + bias);
                if (wild) {
                    int32_t hv = clampi((v + bias) * 3 >> 1, -24000, 24000);
                    sv += (int32_t)(((int64_t)(hv - sv) * wild) >> 15);
                }
                sv -= bias;
                y[i] = clampi(sv, -32767, 32767);
                int32_t ay = y[i] < 0 ? -y[i] : y[i];
                if (ay > opeak[i]) opeak[i] = ay;
                /* the pitch reading: upward crossings of the low-pass, with a margin against the hiss */
                int32_t al = lp < 0 ? -lp : lp;
                if (al > lpk[i]) lpk[i] = al;
                int32_t hy = c->lp_lev >> 3;
                if (lp < -hy - 64) c->armed = 1;
                else if (c->armed && lp >= 0 && c->lp_prev < 0) {
                    uint32_t num = (uint32_t)(-c->lp_prev), den = (uint32_t)(lp - c->lp_prev) + 1u;   /* (32 bits) */
                    while (den > 0x7FFFFFu) { num >>= 1; den >>= 1; }
                    uint32_t fr = (num << 8) / den;
                    uint32_t t = (frame_n + s - 1u) * 256u + (fr > 255u ? 255u : fr);
                    if (!c->cross_n) c->cross_first = t;
                    c->cross_last = t;
                    c->cross_n++;
                    c->armed = 0;
                }
                c->lp_prev = lp;
                if (c->strike_env) { c->strike_env -= (c->strike_env >> 9) + 1; if (c->strike_env < 64) c->strike_env = 0; }
            }
            for (uint32_t i = 0; i < NCH; i++) dl[i][dl_w & (DL_N - 1u)] = (int16_t)y[i];
            dl_w++;
            /* the desk's output: the three channels, the echo (an aux send, its return into the inputs) */
            int32_t sum = ((y[0] + y[1] + y[2]) * 10923) >> 15;
            uint32_t ei = (uint32_t)elen;
            int32_t e = echo_buf[(echo_w - ei) & (ECHO_N - 1u)] * 2;
            echo_lp += (e - echo_lp) >> 2;      /* (the repeats a little darker) */
            e = echo_lp;
            echo_buf[echo_w & (ECHO_N - 1u)] = (int16_t)(softq(sum + ((e * echo_fb) >> 15)) >> 1);
            echo_w++;
            echo_back = e;
            int32_t o = sum + ((e * echo_mix) >> 15);
            o = (int32_t)(((int64_t)o * level_q15) >> 15);
            /* the end of the line: DC, the limiter (quick up, slow down), the soft ceiling */
            out_dc += o - (out_dc >> 9);
            o -= out_dc >> 9;
            int32_t a = o < 0 ? -o : o;
            if (a > lim_env) lim_env += (a - lim_env) >> 1; else lim_env -= lim_env >> 12;
            int32_t lg = lim_env > 12000 ? (int32_t)(393216000u / (uint32_t)lim_env) : Q15;
            o = mul15(o, lg);
            o = mul15(softq(o * 2), 16000);
            out[2u * (b + s)] += o;
            out[2u * (b + s) + 1u] += o;
        }
        frame_n += n;
        /* ---- once a block: the levels, the rider's reading, the pitch reading */
        static uint32_t win;
        win += n;
        for (uint32_t i = 0; i < NCH; i++) {
            chan_t *c = &ch[i];
            if (peak[i] > c->agc_lev) c->agc_lev += (peak[i] - c->agc_lev) >> 1;
            else c->agc_lev -= c->agc_lev >> 6;
            if (opeak[i] > c->lev) c->lev = opeak[i]; else c->lev -= c->lev >> 5;
            if (lpk[i] > c->lp_lev) c->lp_lev = lpk[i]; else c->lp_lev -= c->lp_lev >> 6;
            ch_lev_pub[i] = c->lev;
        }
        if (win >= 4096u) {
            win = 0;
            for (uint32_t i = 0; i < NCH; i++) {
                chan_t *c = &ch[i];
                ch_period_pub[i] = c->cross_n >= 3u && c->lev > 300 ? (c->cross_last - c->cross_first) / (c->cross_n - 1u) : 0u;
                c->cross_n = 0;
            }
            out_lev_pub = lim_env;
            lim_pub = lim_env > 12000 ? (int32_t)(393216000u / (uint32_t)lim_env) : Q15;
            echo_lev_pub = echo_lp < 0 ? -echo_lp : echo_lp;
        }
    }
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* LARSEN: an FM-1 firmware on Dinghy. A no-input mixing desk: three channels feeding back into themselves, no
 * oscillator anywhere. The keys move the howl's pitch; a limiter keeps it safe; the SEQ records your knobs.
 *
 *   HOME  the desk: three channels, each its pitch reading, its level and its loop gain against THE EDGE; the routing.
 *         The faders of channels 1, 2, 3 (50 is the edge), TAME / WILD
 *   FX    the ECHO (an aux send, and its RETURN into the inputs): TIME, FEEDBACK, MIX, RETURN
 *   EDIT  the selected channel's EQ: PITCH, SHARPNESS, LOOP, COLOR. EDIT again: KEYS, GLIDE, SPREAD, LEVEL
 *   ENV   how a key opens the fader: ATTACK, RELEASE, FLOOR (the gain when no key holds it), STRIKE
 *   LFO   TARGET, RATE, DEPTH, SHAPE (the three channels a third of a cycle apart). LFO again: on / off
 *   ARP   PATTERN, RATE, RANGE, GATE. ARP again: on / off
 *   SEQ   32 steps of notes, and MOTION: with PLAY running and REC on, every knob you turn is recorded (4 lanes).
 *         RATE, GATE, LENGTH, MOTION (its speed). Hold SEQ: clear the notes. Hold REC: clear the motion
 *   GLO   KEY, SCALE, TEMPO, OCTAVE (GLO again: MIDI CH, SYNC)
 *   SEL   KICK (a tap on the desk). Hold SEL: HOLD (the channels stay open when the keys let go)
 *   SELECT the channel EDIT works on.  ALGORITHM the ROUTING.  PRESETS the sounds.  SAVE into a USER slot
 *
 * The files: larsen.h (the channels, the routing, the echo, the limiter; the audio interrupt), scale.h (48 scales),
 * this file (the keys, the sounds, the motion lanes, the pages). platform.c and the kit_*.h are Dinghy's. */
#include <stdint.h>
#define APP_NAME "LARSEN"
static void app_idle(void);
static void clock_rt(uint32_t st);
#define LCD_IDLE app_idle                       /* while the screen's DMA runs: MIDI in */
#define MIDI_RT_HOOK(st) clock_rt(st)           /* clock and transport as they arrive: kit_clock.h */
#define LCD_MIRROR 1                            /* FM-1 Mirror: kit_mirror.h */
#define CV_MAX (240u * 150u)
#define BACKUP_TAG0 'L'
#define BACKUP_TAG1 'R'
#include "platform.c"
#if BOARD_SMK37
#include "smk_wheel.h"
#endif

#include "kit_clock.h"
#include "larsen.h"
#include "scale.h"

static void live_note(uint32_t on, uint32_t note, uint32_t vel);
static void live_panic(void);
static void midi_program(uint32_t p);
static void midi_cc(uint32_t n, uint32_t v);
#define MIDI_NOTE(on, note, vel) live_note(on, note, vel)
#define MIDI_PANIC() live_panic()
#define MIDI_PROGRAM(p) midi_program(p)
#define MIDI_CC(n, v) midi_cc(n, v)
#include "kit_midi.h"

static void app_audio(int32_t *out, uint32_t frames)
{
    clock_audio(frames);
    larsen_block(out, frames);
    int32_t vol = midi_vol_q15();
    for (uint32_t i = 0; i < 2u * frames; i++) out[i] = (out[i] * (vol >> 2)) >> 13;
}

#include "kit_mirror.h"
#define BACKUP_STOP() (live_panic(), clock_stop())
#include "kit_backup.h"

/* ---------------------------------------------------------------------------------------------- settings
 * The key, the scale, the tempo are how you play, not the sound: SAVE keeps them with the MIDI settings. */
#define LONG_MS 700u
#define SET_VER 1u
static struct { uint8_t ver, ch, sync_int, tempo, key, scale; int8_t octave; uint8_t xpose_to; } set = {SET_VER, 0, 0, 100, 0, 1, 0, 0};
/* TRANSPOSE (on GLO, the keys): the SEQ and / or the ARP moved by this many steps of the scale */
enum { XT_BOTH, XT_SEQ, XT_ARP, XPOSE_TOS };
static const char *const xpose_to_names[XPOSE_TOS] = {"SEQ+ARP", "SEQ", "ARP"};
static volatile int32_t xpose_steps;

static char *put_num(char *p, int32_t v, int sign)
{
    char tmp[12];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *p++ = '-';
    else if (sign && v > 0) *p++ = '+';
    do { tmp[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}

static char *put_str(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}

static const char *const pc_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

static void scale_apply(void)
{
    scale_select(set.scale);
    scale_now.transpose = (int8_t)set.key;
}

/* a played note -> the pitch that sounds: the nearest note of the scale (CHROMATIC: itself), with its cents */
static int32_t snap_pitch(int32_t note) { return scale_step_pitch(scale_note_step(note)); }
static int32_t seq_pitch_of(uint8_t note)       /* (the ISR) the SEQ's note, TRANSPOSEd */
{
    int32_t t = set.xpose_to == XT_ARP ? 0 : xpose_steps;
    return scale_step_pitch(scale_note_step(note) + t);
}
static int32_t lowest_note(void) { return 53 + 12 * set.octave; }   /* F3 (the lowest key), by OCT- / OCT+ */

/* ---------------------------------------------------------------------------------------------- the sound
 * Every setting of a sound is one byte in pat.v[]: the pages, SAVE, the motion lanes all work on it by number. */
enum {
    PR_FB = 0, PR_PITCH = 3, PR_SHARP = 6, PR_LOOP = 9, PR_COLOR = 12,   /* three each: channel 1, 2, 3 */
    PR_TAME = 15, PR_ROUTE, PR_KEYS, PR_GLIDE, PR_SPREAD, PR_LEVEL,
    PR_ATK, PR_REL, PR_FLOOR, PR_STRIKE,
    PR_LFO_TGT, PR_LFO_RATE, PR_LFO_DEPTH, PR_LFO_SHAPE, PR_LFO_ON,
    PR_ECHO_TIME, PR_ECHO_FB, PR_ECHO_MIX, PR_ECHO_RET,
    PR_ARP_PAT, PR_ARP_RATE, PR_ARP_OCT, PR_ARP_GATE, PR_ARP_ON,
    NPARAM
};
static const char *const echo_time_names[] = {"1/16", "1/8", "1/8 D", "1/4", "1/4 D", "1/2"};
static const uint16_t echo_quarters_q8[] = {64, 128, 192, 256, 384, 512};
#define ECHO_TIMES 6u
typedef struct { uint8_t lo, hi, step; } pdef_t;
static const pdef_t pdef[NPARAM] = {
    {0, 100, 1}, {0, 100, 1}, {0, 100, 1},       /* FEEDBACK (the fader: 50 is the edge) */
    {24, 108, 1}, {24, 108, 1}, {24, 108, 1},    /* PITCH: a note (the knob walks the scale) */
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2},       /* SHARPNESS */
    {0, 16, 1}, {0, 16, 1}, {0, 16, 1},          /* LOOP: whole waves (0: TIGHT) */
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2},       /* COLOR */
    {0, 100, 2}, {0, ROUTES - 1, 1}, {0, KEYS_MODES - 1, 1}, {0, 100, 2}, {0, SPREADS - 1, 1}, {0, 100, 2},
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, LFO_TARGETS - 1, 1}, {0, 100, 2}, {0, 100, 2}, {0, LFO_SHAPES - 1, 1}, {0, 1, 1},
    {0, ECHO_TIMES - 1, 1}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, ARP_PATTERNS - 1, 1}, {0, ARP_RATES - 1, 1}, {1, 3, 1}, {5, 100, 5}, {0, 2, 1},   /* ARP: OFF, ON, LATCH */
};

typedef struct { uint8_t v[NPARAM]; uint8_t pad[64 - NPARAM]; } patch_t;
static patch_t pat;

static const uint8_t defaults[NPARAM] = {
    58, 58, 58,   57, 64, 69,   56, 56, 56,   0, 0, 0,   8, 8, 8,
    30, R_SOLO, K_POLY, 20, SP_UNISON, 80,
    20, 55, 0, 40,
    LT_FEEDBACK, 30, 25, LS_SINE, 0,
    3, 35, 20, 0,
    AP_UP, 4, 1, 50, 0,
};

#define FACTORY 8u
#define USERS 8u
static const char *const factory_names[FACTORY] = {
    "FIRST HOWL", "GLASS ORGAN", "THE EDGE", "BAD CABLE", "RING OF THREE", "SUBMARINE", "WASP NEST", "TIDE POOL"
};
/* a factory sound: the defaults, then these settings changed (number, value; 0xFF ends it) */
static const uint8_t factory_diff[FACTORY][48] = {
    {0xFF},
    {PR_TAME, 0, PR_SHARP, 80, PR_SHARP + 1, 80, PR_SHARP + 2, 80, PR_FB, 56, PR_FB + 1, 56, PR_FB + 2, 56, PR_ATK, 34,
     PR_REL, 62, PR_ECHO_MIX, 32, PR_COLOR, 0, PR_COLOR + 1, 0, PR_COLOR + 2, 0, 0xFF},
    {PR_FLOOR, 100, PR_FB, 51, PR_FB + 1, 50, PR_FB + 2, 50, PR_KEYS, K_ALL, PR_SPREAD, SP_OCTAVES, PR_TAME, 44,
     PR_LFO_ON, 1, PR_LFO_TGT, LT_FEEDBACK, PR_LFO_RATE, 22, PR_LFO_DEPTH, 36, PR_ATK, 50, PR_REL, 70, 0xFF},
    {PR_TAME, 86, PR_COLOR, 40, PR_COLOR + 1, 30, PR_COLOR + 2, 46, PR_FB, 64, PR_FB + 1, 62, PR_FB + 2, 66,
     PR_SHARP, 34, PR_SHARP + 1, 34, PR_SHARP + 2, 34, PR_LOOP, 5, PR_LOOP + 1, 3, PR_ROUTE, R_PAIR, PR_ECHO_MIX, 10, 0xFF},
    {PR_ROUTE, R_RING, PR_FB, 57, PR_FB + 1, 57, PR_FB + 2, 57, PR_KEYS, K_ALL, PR_SPREAD, SP_UNISON, PR_FLOOR, 60,
     PR_SHARP, 24, PR_SHARP + 1, 24, PR_SHARP + 2, 24, PR_TAME, 40, PR_ATK, 40, PR_REL, 66, PR_ECHO_MIX, 26, PR_LEVEL, 50,
     PR_LFO_ON, 1, PR_LFO_TGT, LT_PITCH, PR_LFO_RATE, 12, PR_LFO_DEPTH, 4, 0xFF},
    {PR_PITCH, 36, PR_PITCH + 1, 43, PR_PITCH + 2, 48, PR_LOOP, 3, PR_LOOP + 1, 2, PR_LOOP + 2, 4, PR_SHARP, 70,
     PR_SHARP + 1, 70, PR_SHARP + 2, 70, PR_GLIDE, 60, PR_ECHO_RET, 30, PR_ECHO_FB, 45, PR_FB, 57, PR_FB + 1, 57,
     PR_FB + 2, 57, PR_TAME, 24, PR_LFO_ON, 1, PR_LFO_TGT, LT_PITCH, PR_LFO_RATE, 16, PR_LFO_DEPTH, 10, 0xFF},
    {PR_ROUTE, R_ALL, PR_TAME, 70, PR_FB, 58, PR_FB + 1, 60, PR_FB + 2, 58, PR_COLOR, 20, PR_COLOR + 1, 20,
     PR_COLOR + 2, 20, PR_LFO_ON, 1, PR_LFO_TGT, LT_LOOP, PR_LFO_SHAPE, LS_RANDOM, PR_LFO_RATE, 56, PR_LFO_DEPTH, 44,
     PR_LOOP, 2, PR_LOOP + 1, 3, PR_LOOP + 2, 5, 0xFF},
    {PR_FLOOR, 100, PR_ROUTE, R_CHAIN, PR_KEYS, K_ALL, PR_SPREAD, SP_MAJOR, PR_ECHO_RET, 44, PR_ECHO_FB, 52,
     PR_ECHO_MIX, 40, PR_TAME, 34, PR_LFO_ON, 1, PR_LFO_TGT, LT_PITCH, PR_LFO_RATE, 8, PR_LFO_DEPTH, 6,
     PR_FB, 52, PR_FB + 1, 51, PR_FB + 2, 51, PR_ATK, 60, PR_REL, 74, PR_GLIDE, 50, 0xFF},
};

static struct { uint32_t magic; patch_t user[USERS]; } store;
#define PRESET_MAGIC 0x314E534Cu                /* "LSN1" */
#define PRESET_BLOB 0u
static uint8_t preset, last_user = FACTORY;

static void preset_name(uint8_t p, char *b)
{
    if (p < FACTORY) { put_str(b, factory_names[p]); return; }
    put_str(b, "USER ");
    b[5] = (char)('1' + p - FACTORY);
    b[6] = 0;
}

static int patch_ok(const patch_t *s)           /* a sound read from flash, checked value by value */
{
    for (uint32_t i = 0; i < NPARAM; i++) if (s->v[i] < pdef[i].lo || s->v[i] > pdef[i].hi) return 0;
    return 1;
}

static void factory_patch(uint8_t i, patch_t *p)
{
    for (uint32_t k = 0; k < sizeof p->pad; k++) p->pad[k] = 0;
    for (uint32_t k = 0; k < NPARAM; k++) p->v[k] = defaults[k];
    const uint8_t *d = factory_diff[i % FACTORY];
    for (uint32_t k = 0; k + 1u < sizeof factory_diff[0] && d[k] != 0xFF; k += 2) if (d[k] < NPARAM) p->v[d[k]] = d[k + 1];
}

static uint8_t pitch_sent[NCH] = {0xFF, 0xFF, 0xFF};   /* the PITCH knobs the ISR has been told */

static void preset_load(uint8_t p)
{
    if (p >= FACTORY + USERS) p = 0;
    preset = p;
    patch_t next;
    if (p < FACTORY) factory_patch(p, &next);
    else { next = store.user[p - FACTORY]; if (!patch_ok(&next)) factory_patch(p % FACTORY, &next); }
    pat = next;
    if (p >= FACTORY) last_user = p;
    for (uint32_t i = 0; i < NCH; i++) pitch_sent[i] = 0xFF;
}

static void presets_init(void)
{
    if (blob_load(PRESET_BLOB, &store, sizeof store) < 0 || store.magic != PRESET_MAGIC) {
        store.magic = PRESET_MAGIC;
        for (uint32_t i = 0; i < USERS; i++) factory_patch((uint8_t)i, &store.user[i]);
    }
    for (uint32_t i = 0; i < USERS; i++) if (!patch_ok(&store.user[i])) factory_patch((uint8_t)i, &store.user[i]);
}

static void midi_program(uint32_t p) { preset_load((uint8_t)(p % (FACTORY + USERS))); }

/* ------------------------------------------------------------------------------------- the derived settings */
static uint32_t blocks_of(uint32_t ms) { uint32_t b = ms * 2756u / 1000u; return b ? b : 1u; }
static uint32_t glide_ms(void) { return pat.v[PR_GLIDE] ? time_ms[10 + pat.v[PR_GLIDE] * 60u / 100u] : 0u; }
static uint32_t lfo_mhz(void)                   /* 0.02 .. 10 Hz, in thousandths */
{
    uint32_t e = pat.v[PR_LFO_RATE] * 9u * 768u / 100u, oct = e / 768u;
    return ((20u * (exp2_q30[e % 768u] >> 14)) >> 16) << oct;
}
static uint32_t bpm_now(void) { uint32_t b = (clock_bpm10() + 5u) / 10u; return b < 30u ? 30u : b > 300u ? 300u : b; }
static const uint8_t seq_div_ix[] = {2, 4, 6};  /* SEQ RATE: 1/8, 1/16, 1/32 (arp_div's) */
static const char *const seq_rate_names[] = {"1/8", "1/16", "1/32"};
enum { MO_OFF, MO_HALF, MO_ONE, MO_DOUBLE, MO_BACK, MOTION_SPEEDS };
static const char *const motion_names[MOTION_SPEEDS] = {"OFF", "HALF", "AS RECORDED", "DOUBLE", "BACKWARDS"};
static struct { uint8_t rate, gate, motion, pad; } seqset = {1, 60, MO_ONE, 0};
static uint32_t fader_q14(uint8_t v) { return 9830u + v * 131u; }   /* 0.6 .. 1.91; 50: 1.0, THE EDGE */
static uint32_t echo_samples(void)
{
    uint32_t s = 2646000u / bpm_now() * echo_quarters_q8[pat.v[PR_ECHO_TIME] % ECHO_TIMES] >> 8;   /* 44100 x 60 */
    return s > ECHO_N - 8u ? ECHO_N - 8u : s;
}

static void sound_publish(void)
{
    for (uint32_t i = 0; i < NCH; i++) {
        ch_fader_q14[i] = (int32_t)fader_q14(pat.v[PR_FB + i]);
        ch_k_q16[i] = (int32_t)sharp_k[pat.v[PR_SHARP + i]];
        ch_loop_n[i] = pat.v[PR_LOOP + i];
        ch_color_q15[i] = pat.v[PR_COLOR + i] * pat.v[PR_COLOR + i] * 3;
        if (pat.v[PR_PITCH + i] != pitch_sent[i]) {   /* a PITCH knob moved: the band moves (the keys move it too) */
            pitch_sent[i] = pat.v[PR_PITCH + i];
            ev_send(EV_PITCH, (uint8_t)i, snap_pitch(pat.v[PR_PITCH + i]));
        }
    }
    int32_t t = pat.v[PR_TAME];
    tame_q15 = t < 50 ? (50 - t) * 655 : 0;
    wild_q15 = t > 50 ? (t - 50) * 655 : 0;
    route = pat.v[PR_ROUTE];
    keys_mode = pat.v[PR_KEYS];
    spread = pat.v[PR_SPREAD];
    glide_q8 = glide_ms() ? (int32_t)(3072u / blocks_of(glide_ms())) + 1 : 0;   /* (an octave in the GLIDE time) */
    level_q15 = pat.v[PR_LEVEL] * 327;
    atk_step = (int32_t)(32767u / blocks_of(time_ms[pat.v[PR_ATK]]));
    rel_step = (int32_t)(32767u / blocks_of(time_ms[pat.v[PR_REL]]));
    if (!atk_step) atk_step = 1;
    if (!rel_step) rel_step = 1;
    floor_q15 = pat.v[PR_FLOOR] * 327;
    strike_q15 = pat.v[PR_STRIKE] * 200;        /* (at 100: a ping of 0.6) */
    lfo_inc = lfo_mhz() * 97392u / 1000u;
    lfo_on_now = pat.v[PR_LFO_ON];
    lfo_depth_q15 = pat.v[PR_LFO_DEPTH] * 327;
    lfo_target = pat.v[PR_LFO_TGT];
    lfo_shape = pat.v[PR_LFO_SHAPE];
    echo_len = (int32_t)echo_samples();
    echo_fb_q15 = pat.v[PR_ECHO_FB] * 300;      /* (up to 0.92) */
    echo_mix_q15 = pat.v[PR_ECHO_MIX] * 327;
    echo_ret_q15 = pat.v[PR_ECHO_RET] * 327;
    arp_on = pat.v[PR_ARP_ON] != 0;
    arp_pattern = pat.v[PR_ARP_PAT];
    arp_rate = pat.v[PR_ARP_RATE];
    arp_octaves = pat.v[PR_ARP_OCT];
    arp_gate_q8 = pat.v[PR_ARP_GATE] * 256u / 100u;
    seq_rate = seq_div_ix[seqset.rate % 3u];
    seq_gate_q8 = seqset.gate * 256u / 100u;
    fx_bpm = bpm_now();
}

/* ---------------------------------------------------------------------------------------------- playing
 * The keys and MIDI go to the channels (ARP off) or into the held list the ARP plays from (ARP on). */
static uint8_t held_note[HELD_MAX], held_n;
static uint8_t rec_on;
static uint8_t sel = 0;                         /* the channel EDIT works on (SELECT) */

static void held_publish(void)
{
    held_pub.n = 0;                             /* (the ISR may see it half done: a note short for a block) */
    int32_t t = set.xpose_to == XT_SEQ ? 0 : xpose_steps;
    for (uint8_t i = 0; i < held_n; i++) {
        held_pub.note[i] = held_note[i];
        held_pub.pitch[i] = (int16_t)scale_step_pitch(scale_note_step(held_note[i]) + t);
    }
    held_pub.n = held_n;
    held_seq++;
}
static void held_add(uint8_t note)
{
    for (uint8_t i = 0; i < held_n; i++) if (held_note[i] == note) return;
    if (held_n < HELD_MAX) held_note[held_n++] = note;
    held_publish();
}
static void held_remove(uint8_t note)
{
    for (uint8_t i = 0; i < held_n; i++)
        if (held_note[i] == note) { for (uint8_t j = i; j + 1u < held_n; j++) held_note[j] = held_note[j + 1u]; held_n--; break; }
    held_publish();
}

/* the ARP's notes: the keys held; LATCH: they stay when you let go, and the next key after letting go of all of them
 * starts a new set (keys held together add to it) */
#define ARP_LATCH 2u
static uint8_t arp_fingers;                     /* keys down into the ARP now */
static void arp_key(uint8_t on, uint8_t note)
{
    if (pat.v[PR_ARP_ON] != ARP_LATCH) { if (on) held_add(note); else held_remove(note); return; }
    if (on) { if (!arp_fingers) held_n = 0; arp_fingers++; held_add(note); }
    else if (arp_fingers) arp_fingers--;
}

static void seq_record(uint8_t note);
static void play(uint8_t on, uint8_t note)      /* a key or MIDI, through the ARP when it is on */
{
    uint32_t ch_out = midi_out_ch();
    if (on) midi_send(0x90u | ch_out, note, 100u);
    else midi_send(0x80u | ch_out, note, 0);
    if (pat.v[PR_ARP_ON]) arp_key(on, note);
    else note_send(on, note, snap_pitch(note), 0);
    if (on && rec_on) seq_record(note);
}

static void all_off(void)
{
    held_n = 0;
    arp_fingers = 0;
    held_publish();
    note_send(2, 0, 0, 0);
}

/* ---------------------------------------------------------------------------------------------------- SEQ */
static uint8_t rec_fresh;
static void seq_record(uint8_t note)            /* (0: a rest) stopped: the next step; playing: the step now */
{
    if (clk_run && seq.n && seq_step_pub >= 0) { seq.note[seq_step_pub % seq.n] = note; return; }
    if (rec_fresh) { seq.n = 0; rec_fresh = 0; }
    if (seq.n < SEQ_MAX) { seq.note[seq.n] = note; seq.n++; }
}

/* ---------------------------------------------------------------------------------------------- MOTION
 * Four lanes, each one setting's moves over the loop (the SEQ's length, or two bars with no SEQ): 64 points, played
 * back in straight lines between them. A knob turned with REC on and PLAY running is written into a lane (its own,
 * or a free one); turned without REC, the lane lets go of it until the loop comes round again. */
#define LANES 4u
#define PTS 64u
static struct { uint8_t id, suspended, pad[2]; uint8_t pt[PTS]; } lane[LANES] = {{0xFF}, {0xFF}, {0xFF}, {0xFF}};
static uint8_t writing = 0xFF;                  /* the lane being written now */
static uint32_t writing_at, write_last;          /* when its knob last moved; the last point written */
static int32_t motion_pos_prev = -1;

static uint32_t motion_loop_ticks(void) { return seq.n ? seq.n * (uint32_t)arp_div[seq_rate % ARP_RATES] : 192u; }
static int32_t motion_pos(void)                 /* where the loop is: 0 .. PTS x 256 - 1 (-1: stopped or OFF) */
{
    if (!clk_run || seqset.motion == MO_OFF) return -1;
    uint32_t L = motion_loop_ticks(), t = clk_tick;
    if (seqset.motion == MO_HALF) L *= 2u;
    if (seqset.motion == MO_DOUBLE) t *= 2u;
    int32_t p = (int32_t)((t % L) * PTS * 256u / L);
    return seqset.motion == MO_BACK ? (int32_t)(PTS * 256u) - 1 - p : p;
}
static uint32_t lanes_used(void) { uint32_t n = 0; for (uint32_t i = 0; i < LANES; i++) n += lane[i].id != 0xFF; return n; }

static const char *message;
static uint32_t message_at;
static void say(const char *text) { message = text; message_at = fm1_ms; }

static void motion_touch(uint8_t id, uint8_t before)   /* a knob turned: record it, or let it be played by hand */
{
    int32_t pos = motion_pos();
    uint32_t i;
    for (i = 0; i < LANES; i++) if (lane[i].id == id) break;
    if (!(rec_on && pos >= 0)) {
        if (i < LANES && pos >= 0) lane[i].suspended = 1;
        return;
    }
    if (i == LANES) {
        for (i = 0; i < LANES; i++) if (lane[i].id == 0xFF) break;
        if (i == LANES) { say("MOTION: 4 LANES FULL (HOLD REC: CLEAR)"); return; }
        lane[i].id = id;
        for (uint32_t k = 0; k < PTS; k++) lane[i].pt[k] = before;
    }
    if (writing != i) write_last = (uint32_t)pos >> 8;
    writing = (uint8_t)i;
    writing_at = fm1_ms;
    lane[i].suspended = 0;
}

static void motion_clear(void)
{
    for (uint32_t i = 0; i < LANES; i++) { lane[i].id = 0xFF; lane[i].suspended = 0; }
    writing = 0xFF;
}

static void motion_poll(uint32_t now)
{
    int32_t pos = motion_pos();
    if (pos < 0) { writing = 0xFF; motion_pos_prev = -1; return; }
    uint8_t wrapped = motion_pos_prev >= 0 && (seqset.motion == MO_BACK ? pos > motion_pos_prev : pos < motion_pos_prev);
    motion_pos_prev = pos;
    if (wrapped) for (uint32_t i = 0; i < LANES; i++) lane[i].suspended = 0;
    if (writing != 0xFF && (!rec_on || now - writing_at > 500u)) writing = 0xFF;
    uint32_t at = (uint32_t)pos >> 8;
    if (writing != 0xFF) {                      /* the moving knob, into every point passed since the last */
        uint8_t v = pat.v[lane[writing].id];
        uint32_t k = write_last;
        for (uint32_t n = 0; n < PTS && k != at; n++) { k = seqset.motion == MO_BACK ? (k + PTS - 1u) % PTS : (k + 1u) % PTS; lane[writing].pt[k] = v; }
        lane[writing].pt[at] = v;
        write_last = at;
    }
    for (uint32_t i = 0; i < LANES; i++) {
        if (lane[i].id == 0xFF || lane[i].suspended || i == writing) continue;
        int32_t a = lane[i].pt[at], b = lane[i].pt[(at + 1u) % PTS], f = pos & 255;
        if (seqset.motion == MO_BACK) b = lane[i].pt[(at + PTS - 1u) % PTS], f = 255 - f;
        int32_t v = a + (((b - a) * f + 128) >> 8);
        if (lane[i].id >= PR_PITCH && lane[i].id < PR_PITCH + 3) v = f < 128 ? a : b;   /* (a pitch: from note to note) */
        pat.v[lane[i].id] = (uint8_t)clampi(v, pdef[lane[i].id].lo, pdef[lane[i].id].hi);
    }
}

/* ---------------------------------------------------------------------------------------------- MIDI in */
static uint8_t midi_held[128 / 8];
static void live_note(uint32_t on, uint32_t note, uint32_t vel)
{
    (void)vel;
    note &= 127u;
    if (on) midi_held[note / 8u] |= (uint8_t)(1u << (note % 8u));
    else midi_held[note / 8u] &= (uint8_t)~(1u << (note % 8u));
    if (pat.v[PR_ARP_ON]) arp_key((uint8_t)on, (uint8_t)note);
    else note_send((uint8_t)on, (uint8_t)note, snap_pitch((int32_t)note), 0);
    if (on && rec_on) seq_record((uint8_t)note);
}
static void live_panic(void)
{
    for (uint32_t i = 0; i < sizeof midi_held; i++) midi_held[i] = 0;
    all_off();
}
static void midi_cc(uint32_t n, uint32_t v)
{
    if (n >= 20u && n <= 22u) pat.v[PR_FB + n - 20u] = (uint8_t)(v * 100u / 127u);   /* CC 20 21 22: the faders */
    if (n == 74u) pat.v[PR_TAME] = (uint8_t)(v * 100u / 127u);
}

/* --------------------------------------------------------------------------------------- the pitch reading */
static int32_t hz_to_pitch(uint32_t hz8)        /* Hz (Q8) -> a pitch (Q8 semitones): a search along the table */
{
    int32_t lo = 0, hi = 127 * 256;
    while (lo < hi) { int32_t mid = (lo + hi + 1) / 2; if (pitch_hz_q8(mid) <= hz8) lo = mid; else hi = mid - 1; }
    return lo;
}
static int32_t heard_pitch(uint32_t i)          /* the pitch a channel howls at (-1: none clear) */
{
    uint32_t per = ch_period_pub[i];
    if (per < 256u * 3u) return -1;
    return hz_to_pitch(2890137600u / per);       /* 44100 x 256 x 256 / period (Q8) */
}
static char *put_note(char *b, int32_t pitch)   /* "A3" (the nearest note) */
{
    int32_t n = (pitch + 128) >> 8;
    char *p = put_str(b, pc_names[n % 12]);
    return put_num(p, n / 12 - 1, 0);
}
static char *put_cents(char *b, int32_t pitch)  /* "+12" (cents off the nearest note; "" within 3) */
{
    int32_t c = (pitch - (((pitch + 128) >> 8) << 8)) * 100 / 256;
    if (c > -4 && c < 4) { *b = 0; return b; }
    return put_num(b, c, 1);
}

/* -------------------------------------------------------------------------------------------- the screen
 * As LOOPHEADS, BUOY, PLUMB, SWELL, SINEFX: IBM Plex Mono, the title and the battery on top, the SOUND LINE under it
 * on every page, a picture, the four knobs numbered underneath, a hint at the bottom. A meter's green for LARSEN, its
 * amber and red for a loop going over; each channel its own colour. */
#include "ui_font.h"
#include "larsen_boot_logo.h"

#define C_BG RGB(17, 21, 29)
#define C_INK RGB(236, 230, 214)
#define C_INK_DIM RGB(120, 118, 112)
#define C_GREEN RGB(140, 224, 124)
#define C_GREEN_DIM RGB(50, 96, 52)
#define C_AMBER RGB(244, 196, 48)
#define C_RED RGB(255, 92, 72)
#define C_OFF RGB(136, 142, 158)
#define C_RULE RGB(40, 46, 64)
#define C_GRAPH RGB(28, 34, 46)
#define UI_LEFT 15u
#define UI_WIDTH 210u
#define UI_FOOTER_Y 218u
#define UI_BATTERY_WIDTH 27u
#define LINE_Y 46u
#define PIC_Y 66u
#define PIC_H 64u
#define ROW_Y 136u
#define ROW_H 19u
#define BOOT_LOGO_MS 1800u

static const uint16_t ch_colour[NCH] = {RGB(110, 172, 250), RGB(240, 132, 200), RGB(95, 212, 196)};
enum { P_HOME, P_FX, P_EDIT, P_ENV, P_LFO, P_ARP, P_SEQ, P_GLO };
static uint8_t edit_page2, glo_page2;

static void ui_text(uint32_t x, uint32_t y, uint32_t width, const felucca_font_t *font, const char *text, uint16_t color, int align)
{
    draw_text_box_bg(x, y, width, font, text, color, align, C_BG);
}
static void ui_divider(uint32_t y, uint16_t color) { lcd_fill(UI_LEFT, y, UI_WIDTH, 1, color); }
static void ui_footer(const char *hint, uint16_t color) { ui_text(UI_LEFT, UI_FOOTER_Y, UI_WIDTH, &UI_SMALL, hint, color, 1); }

static void ui_row(uint32_t knob, const char *label, const char *value, uint16_t value_colour)
{
    char n[3] = {(char)('1' + knob), ' ', 0};
    cv_begin(UI_WIDTH, UI_BODY.h, C_BG);
    if (*label || *value) {                     /* (no label: the value takes the row, as a long scale name) */
        int32_t x = cv_text(0, 0, &UI_BODY, n, C_OFF, C_BG);
        if (*label) cv_text(x, 0, &UI_BODY, label, C_INK, C_BG);
        cv_text((int32_t)UI_WIDTH - text_w(&UI_BODY, value), 0, &UI_BODY, value, value_colour, C_BG);
    }
    cv_blit(UI_LEFT, ROW_Y + knob * ROW_H);
}

#if !BOARD_SMK37
static uint8_t read_battery_level(uint32_t now)
{
    static uint32_t last_read;
    static int32_t average;
    static uint8_t level = UINT8_MAX;
    if (now - last_read >= 250u) {
        last_read = now;
        int32_t raw = fm1_adc_read(FM1_ADC_BATT);
        if (raw > 0) {
            average = average ? average + (raw * 16 - average) / 4 : raw * 16;
            level = average >= 591 * 16 ? 3 : average >= 561 * 16 ? 2 : average >= 531 * 16 ? 1 : 0;
        }
    }
    return level;
}

static void draw_battery(uint8_t level)
{
    uint16_t outline = level == UINT8_MAX ? C_RULE : C_OFF;
    cv_begin(UI_BATTERY_WIDTH, 12, C_BG);
    cv_rect(0, 0, 24, 12, outline);
    cv_rect(1, 1, 22, 10, C_BG);
    cv_rect(24, 4, 3, 4, outline);
    if (level != UINT8_MAX)
        for (uint32_t i = 0; i < level; i++) cv_rect(3 + i * 6, 3, 5, 6, C_GREEN);
    cv_blit(UI_LEFT + UI_WIDTH - UI_BATTERY_WIDTH, 17);
}
#endif

static void draw_boot_logo(void)
{
    lcd_fill(0, 0, 240, 240, C_BG);
    uint32_t run = 0, remaining = 0;
    uint16_t color = 0;
    for (uint32_t y = 0; y < BOOT_LOGO_HEIGHT; y += cv_h) {
        cv_begin(BOOT_LOGO_WIDTH, BOOT_LOGO_HEIGHT - y, C_BG);
        uint16_t *pixel = cv_px;
        uint32_t pixels = cv_w * cv_h;
        while (pixels) {
            if (!remaining) {
                remaining = boot_logo_runs[run++];
                color = swap16(boot_logo_runs[run++]);
            }
            uint32_t count = remaining < pixels ? remaining : pixels;
            remaining -= count;
            pixels -= count;
            while (count--) *pixel++ = color;
        }
        cv_blit(BOOT_LOGO_X, BOOT_LOGO_Y + y);
    }
    ui_text(UI_LEFT, 214, UI_WIDTH, &UI_SMALL, "v" APP_VER, C_OFF, 1);
}

static void fmt(char *b, int32_t v, const char *unit) { put_str(put_num(b, v, 0), unit); }
static void fmt_ms(char *b, uint32_t ms)
{
    if (ms < 1000u) { fmt(b, (int32_t)ms, " MS"); return; }
    char *p = put_num(b, (int32_t)(ms / 1000u), 0);
    if (ms < 10000u && ms % 1000u) { *p++ = '.'; *p++ = (char)('0' + ms % 1000u / 100u); }
    put_str(p, " S");
}
static void fmt_hz(char *b, uint32_t mhz)
{
    char *p;
    if (mhz < 1000u) { p = put_str(b, "0."); *p++ = (char)('0' + mhz / 100u); *p++ = (char)('0' + mhz / 10u % 10u); put_str(p, " HZ"); return; }
    p = put_num(b, (int32_t)(mhz / 1000u), 0);
    *p++ = '.'; *p++ = (char)('0' + mhz % 1000u / 100u);
    put_str(p, " HZ");
}

static void cv_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    for (int32_t dy = -r; dy <= r; dy++)
        for (int32_t dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r + r / 2) cv_pset(cx + dx, cy + dy, c);
}
static void cv_ring(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    for (int32_t dy = -r; dy <= r; dy++)
        for (int32_t dx = -r; dx <= r; dx++) {
            int32_t d = dx * dx + dy * dy;
            if (d <= r * r + r && d >= (r - 1) * (r - 1)) cv_pset(cx + dx, cy + dy, c);
        }
}

static uint16_t level_colour(int32_t lev)       /* a channel's meter: green, amber near the saturator, red in it */
{
    return lev > 24000 ? C_RED : lev > 17000 ? C_AMBER : C_GREEN;
}

/* --- values as words */
static void fmt_fader(char *b, uint8_t v)       /* the fader: its number, and where it stands against the edge */
{
    char *p = put_num(b, v, 0);
    put_str(p, v > 50u ? " OVER" : v == 50u ? " EDGE" : "");
}
static void fmt_tame(char *b, uint8_t t)
{
    if (t == 50u) { put_str(b, "EVEN"); return; }
    char *p = put_str(b, t < 50u ? "TAME " : "WILD ");
    put_str(put_num(p, t < 50u ? (50 - t) * 2 : (t - 50) * 2, 0), "%");
}
static void fmt_param(char *b, uint8_t id)
{
    uint8_t v = pat.v[id];
    if (id < PR_PITCH) { fmt_fader(b, v); return; }
    if (id < PR_SHARP) { put_note(b, snap_pitch(v)); return; }
    if (id < PR_LOOP) { put_num(put_str(b, "Q "), (int32_t)((65536u + sharp_k[v] / 2u) / sharp_k[v]), 0); return; }
    if (id < PR_COLOR) {
        if (!v) put_str(b, "TIGHT"); else fmt(b, v, v == 1u ? " WAVE" : " WAVES");
        return;
    }
    switch (id) {
    case PR_TAME: fmt_tame(b, v); return;
    case PR_ROUTE: put_str(b, route_names[v % ROUTES]); return;
    case PR_KEYS: put_str(b, keys_names[v % KEYS_MODES]); return;
    case PR_GLIDE: if (v) fmt_ms(b, glide_ms()); else put_str(b, "OFF"); return;
    case PR_SPREAD: put_str(b, spread_names[v % SPREADS]); return;
    case PR_ATK: case PR_REL: fmt_ms(b, time_ms[v]); return;
    case PR_FLOOR: if (!v) put_str(b, "SILENT"); else if (v == 100u) put_str(b, "DRONE"); else fmt(b, v, "%"); return;
    case PR_LFO_TGT: put_str(b, lfo_target_names[v % LFO_TARGETS]); return;
    case PR_LFO_RATE: fmt_hz(b, lfo_mhz()); return;
    case PR_LFO_SHAPE: put_str(b, lfo_shape_names[v % LFO_SHAPES]); return;
    case PR_ECHO_TIME: put_str(b, echo_time_names[v % ECHO_TIMES]); return;
    case PR_ARP_PAT: put_str(b, arp_pattern_names[v % ARP_PATTERNS]); return;
    case PR_ARP_RATE: put_str(b, arp_rate_names[v % ARP_RATES]); return;
    case PR_ARP_OCT: fmt(b, v, v == 1u ? " OCTAVE" : " OCTAVES"); return;
    default: fmt(b, v, "%"); return;
    }
}
static const char *param_label(uint8_t id)
{
    static const char *const per_ch[5] = {"FADER", "PITCH", "SHARPNESS", "LOOP", "COLOR"};
    static const char *const rest[] = {"TAME/WILD", "ROUTING", "KEYS", "GLIDE", "SPREAD", "LEVEL", "ATTACK", "RELEASE",
                                       "FLOOR", "STRIKE", "TARGET", "RATE", "DEPTH", "SHAPE", "LFO", "TIME", "FEEDBACK",
                                       "MIX", "RETURN", "PATTERN", "RATE", "RANGE", "GATE", "ARP"};
    return id < PR_TAME ? per_ch[id / 3u] : rest[id - PR_TAME];
}

/* --- the SOUND LINE, on every page: the sound's name, the routing, the output level and the limiter */
static void draw_sound_line(void)
{
    char b[32];
    cv_begin(UI_WIDTH, 16, C_BG);
    preset_name(preset, b);
    int32_t x = cv_text(0, 1, &UI_SMALL, b, C_INK, C_BG);
    cv_text(x + 8, 1, &UI_SMALL, route_names[pat.v[PR_ROUTE] % ROUTES], C_GREEN, C_BG);
    if (hold_on) cv_text((int32_t)UI_WIDTH - 86, 1, &UI_SMALL, "HOLD", C_AMBER, C_BG);
    /* the output: a bar; where the limiter starts pulling, a tick */
    int32_t w = 44, x0 = (int32_t)UI_WIDTH - w, lv = clampi(out_lev_pub * w / 20000, 0, w);
    cv_rect(x0, 6, w, 5, C_GRAPH);
    cv_rect(x0, 6, lv, 5, lim_pub < 30000 ? C_AMBER : C_GREEN_DIM);
    cv_rect(x0 + 12000 * w / 20000, 3, 1, 11, C_OFF);
    cv_blit(UI_LEFT, LINE_Y);
}

/* --- HOME: the desk. Each channel: its number, the pitch it howls at, its level, its loop gain against THE EDGE;
 * under them, the routing (a ring: the channel hears itself; an arrow: one channel into another) */
static void draw_home_pic(void)
{
    cv_begin(224, PIC_H, C_BG);
    const int16_t (*w)[NCH] = route_w[pat.v[PR_ROUTE] % ROUTES];
    for (uint32_t i = 0; i < NCH; i++) {
        int32_t x0 = (int32_t)i * 76, cw = 70;
        char b[16];
        uint16_t cc = ch_colour[i];
        put_num(b, (int32_t)i + 1, 0);
        cv_text(x0, 0, &UI_SMALL, b, cc, C_BG);
        if (i == sel) cv_rect(x0, 13, 7, 1, cc);
        int32_t hp = heard_pitch(i);
        if (hp >= 0) {
            char *p = put_note(b, hp);
            *p++ = ' ';
            put_cents(p, hp);
            cv_text(x0 + 12, 0, &UI_SMALL, b, C_INK, C_BG);
        } else cv_text(x0 + 12, 0, &UI_SMALL, ch_gate_pub >> i & 1u ? "..." : "-", C_INK_DIM, C_BG);
        /* the level */
        int32_t lev = ch_lev_pub[i], lw = clampi(lev * cw / 30000, 0, cw);
        cv_rect(x0, 18, cw, 7, C_GRAPH);
        cv_rect(x0, 18, lw, 7, level_colour(lev));
        /* the loop gain: a line from 0.6 to 1.4, THE EDGE in its middle, the gain now a dot */
        int32_t gx = clampi((ch_gain_pub[i] - 9830) * cw / 13107, 0, cw - 1), ex = cw / 2;
        cv_rect(x0, 32, cw, 1, C_RULE);
        cv_rect(x0 + ex, 28, 1, 9, C_OFF);
        cv_disc(x0 + gx, 32, 3, ch_gain_pub[i] > G_ONE ? C_AMBER : cc);
    }
    /* the routing */
    for (uint32_t to = 0; to < NCH; to++) {
        int32_t cx = (int32_t)to * 76 + 35;
        if (w[to][to]) cv_ring(cx, 48, 5, ch_colour[to]);
        for (uint32_t from = 0; from < NCH; from++) {
            if (from == to || !w[to][from]) continue;
            int32_t fx = (int32_t)from * 76 + 35, far = from > to ? (int32_t)(from - to) : (int32_t)(to - from);
            int32_t y = far == 2 ? 62 : from < to ? 56 : 59;
            int32_t x0 = fx + (to > from ? 8 : -8), x1 = cx + (to > from ? -8 : 8);
            cv_line(x0, y, x1, y, ch_colour[from]);
            int32_t dir = to > from ? -1 : 1;
            cv_line(x1, y, x1 + dir * 3, y - 2, ch_colour[from]);
            cv_line(x1, y, x1 + dir * 3, y + 2, ch_colour[from]);
            if (far == 2) { cv_line(fx, 54, fx, y, ch_colour[from]); cv_line(cx, 54, cx, y, ch_colour[from]); }
        }
    }
    cv_blit(8, PIC_Y);
}

static void param_row(uint32_t knob, uint8_t id, uint16_t colour)
{
    char v[24];
    fmt_param(v, id);
    ui_row(knob, param_label(id), v, colour);
}

static void draw_home_rows(void)
{
    char v[24], l[16];
    for (uint32_t i = 0; i < NCH; i++) {
        put_num(put_str(l, "FADER "), (int32_t)i + 1, 0);
        fmt_fader(v, pat.v[PR_FB + i]);
        ui_row(i, l, v, pat.v[PR_FB + i] > 50u ? C_AMBER : ch_colour[i]);
    }
    param_row(3, PR_TAME, C_GREEN);
}

/* --- EDIT: the selected channel's loop gain across the frequencies (its EQ times its fader), THE EDGE a line:
 * where the curve stands over the line the channel can howl. The pitch asked for, and the pitch it howls at. */
static void draw_edit_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    if (edit_page2) {
        cv_text(0, 4, &UI_SMALL, "HOW THE KEYS PLAY THE DESK", C_GREEN, C_BG);
        static const char *const how[KEYS_MODES] = {"POLY: EACH KEY ITS OWN CHANNEL", "ALL: THE THREE TOGETHER, SPREAD",
                                                    "SELECTED: ONLY CHANNEL (SELECT)"};
        cv_text(0, 24, &UI_SMALL, how[pat.v[PR_KEYS] % KEYS_MODES], C_INK, C_BG);
        if (pat.v[PR_KEYS] == K_ALL) cv_text(0, 42, &UI_SMALL, spread_names[pat.v[PR_SPREAD] % SPREADS], C_OFF, C_BG);
        cv_blit(UI_LEFT, PIC_Y);
        return;
    }
    uint32_t c = sel;
    int32_t base = PIC_H - 4, top = 16, W = (int32_t)UI_WIDTH, H = base - top;
    int32_t target = ch_target_pub[c], qk = (int32_t)sharp_k[pat.v[PR_SHARP + c]];
    int32_t col = pat.v[PR_COLOR + c] * pat.v[PR_COLOR + c] * 3, gain = ch_gain_pub[c];
    if (gain < 4096) gain = (int32_t)fader_q14(pat.v[PR_FB + c]);   /* (closed: show what a key would open) */
    int32_t edge_y = base - H * 16384 / 22938;  /* the axis: gain 0 .. 1.4 */
    int32_t prev = base;
    for (int32_t x = 0; x < W; x++) {
        int32_t p = 24 * 256 + x * (84 * 256) / W;   /* C1 .. C8 across */
        /* |band-pass| = 1 / sqrt(1 + Q^2 (r - 1/r)^2), r = f / f0 (Q12) */
        int32_t ht = (int32_t)(pitch_hz_q8(target) >> 8), hp_ = (int32_t)(pitch_hz_q8(p) >> 8);
        int32_t r = (hp_ << 12) / (ht ? ht : 1), d = r - 16777216 / (r ? r : 1);
        int32_t ad = clampi(d < 0 ? -d : d, 0, 2000000), a = clampi(ad * 1024 / qk, 0, 40000);   /* Q (r - 1/r), Q6 */
        int32_t mag = (int32_t)(4096u * 64u / isqrt32(4096u + (uint32_t)(a * a)));                   /* Q12 */
        mag += (int32_t)(((int64_t)(4096 - mag) * col) >> 15);
        int32_t g = (int32_t)(((int64_t)mag * gain) >> 12);           /* Q14 */
        int32_t y = clampi(base - g * H / 22938, top, base);
        cv_rect(x, y, 1, base - y, g > 16384 ? C_GREEN_DIM : C_GRAPH);
        if (x) cv_line(x - 1, prev, x, y, ch_colour[c]);
        prev = y;
    }
    for (int32_t x = 0; x < W; x += 4) cv_rect(x, edge_y, 2, 1, C_OFF);
    char b[32];
    char *p = put_str(b, "ASKS ");
    put_note(p, target);
    int32_t tx = cv_text(0, 0, &UI_SMALL, b, ch_colour[c], C_BG);
    int32_t hp = heard_pitch(c);
    p = put_str(b, "  HOWLS ");
    if (hp >= 0) { p = put_note(p, hp); *p++ = ' '; put_cents(p, hp); } else put_str(p, "-");
    cv_text(tx, 0, &UI_SMALL, b, hp >= 0 ? C_INK : C_INK_DIM, C_BG);
    cv_text(W - 28, edge_y - 13, &UI_SMALL, "EDGE", C_OFF, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_edit_rows(void)
{
    if (edit_page2) {
        param_row(0, PR_KEYS, C_GREEN);
        param_row(1, PR_GLIDE, C_INK);
        param_row(2, PR_SPREAD, pat.v[PR_KEYS] == K_ALL ? C_GREEN : C_OFF);
        param_row(3, PR_LEVEL, C_INK);
        return;
    }
    for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_PITCH + k * 3u + sel), ch_colour[sel]);
}

/* --- ENV: what a key does to the fader: from the FLOOR up to the fader, and back; THE EDGE a line */
static void draw_env_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t base = PIC_H - 4, top = 12, W = (int32_t)UI_WIDTH, H = base - top;
    int32_t fader = (int32_t)fader_q14(pat.v[PR_FB + sel]), rest = fader * pat.v[PR_FLOOR] / 100;
    int32_t ya = base - fader * H / 31000, yr = base - rest * H / 31000, edge_y = base - 16384 * H / 31000;
    int32_t xa = 6 + pat.v[PR_ATK] * 50 / 100, xr = W - 10 - pat.v[PR_REL] * 60 / 100, prev = yr;
    for (int32_t x = 0; x < W; x++) {
        int32_t y;
        if (x < 6) y = yr;
        else if (x < xa) y = yr + (ya - yr) * (x - 6) / (xa - 6 ? xa - 6 : 1);
        else if (x < xr - 40) y = ya;
        else if (x < xr) y = ya + (yr - ya) * (x - xr + 40) / 40;
        else y = yr;
        cv_rect(x, y, 1, base - y, y < edge_y ? C_GREEN_DIM : C_GRAPH);
        if (x) cv_line(x - 1, prev, x, y, ch_colour[sel]);
        prev = y;
    }
    for (int32_t x = 0; x < W; x += 4) cv_rect(x, edge_y, 2, 1, C_OFF);
    cv_text(W - 28, edge_y - 13, &UI_SMALL, "EDGE", C_OFF, C_BG);
    cv_text(0, 0, &UI_SMALL, "A KEY OPENS THE FADER", ch_colour[sel], C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_env_rows(void)
{
    param_row(0, PR_ATK, C_INK);
    param_row(1, PR_REL, C_INK);
    param_row(2, PR_FLOOR, pat.v[PR_FLOOR] ? C_AMBER : C_INK);
    param_row(3, PR_STRIKE, C_INK);
}

/* --- FX: the echo. The repeats, each a bar; the RETURN an arrow back into the desk */
static void draw_fx_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t base = PIC_H - 6, W = (int32_t)UI_WIDTH;
    int32_t step = 14 + pat.v[PR_ECHO_TIME] * 6, x = 0, h = 30;
    int32_t fb = pat.v[PR_ECHO_FB] * 300, mixh = 4 + 26 * pat.v[PR_ECHO_MIX] / 100;
    cv_rect(0, base, W, 1, C_RULE);
    cv_rect(x, base - h, 6, h, C_INK);          /* the desk's sound, then its repeats */
    x += step;
    h = mixh;
    for (uint32_t r = 0; r < 16u && x < W - 6 && h > 1; r++) {
        cv_rect(x, base - h, 6, h, C_GREEN);
        x += step;
        h = (int32_t)(((int64_t)h * fb) >> 15);
    }
    if (pat.v[PR_ECHO_RET]) {
        int32_t y = 6, c = pat.v[PR_ECHO_RET] > 40u ? C_AMBER : C_INK;
        cv_line(10, y, W - 60, y, (uint16_t)c);
        cv_line(10, y, 14, y - 3, (uint16_t)c);
        cv_line(10, y, 14, y + 3, (uint16_t)c);
        cv_line(10, y, 10, base - 32, (uint16_t)c);
        cv_text(W - 54, y - 6, &UI_SMALL, "RETURN", (uint16_t)c, C_BG);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_fx_rows(void)
{
    param_row(0, PR_ECHO_TIME, C_GREEN);
    param_row(1, PR_ECHO_FB, C_GREEN);
    param_row(2, PR_ECHO_MIX, C_GREEN);
    param_row(3, PR_ECHO_RET, pat.v[PR_ECHO_RET] > 40u ? C_AMBER : C_GREEN);
}

/* --- LFO: its shape, three dots: the channels, a third of a cycle apart */
static int32_t lfo_shape_at(uint32_t ph, uint8_t shape)
{
    switch (shape) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM: { uint32_t s = (ph >> 29) * 2654435761u; return (int32_t)(s >> 16) - 32768; }
    default: return sinq(ph);
    }
}
static void draw_lfo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint8_t shape = pat.v[PR_LFO_SHAPE];
    int32_t mid = PIC_H / 2, depth = pat.v[PR_LFO_ON] ? pat.v[PR_LFO_DEPTH] : 0, prev = mid, amp = depth ? 4 + depth * 24 / 100 : 14;
    uint16_t c = depth ? C_INK : C_INK_DIM;
    for (uint32_t x = 0; x < UI_WIDTH; x++) {
        int32_t y = mid - lfo_shape_at(x * (0xFFFFFFFFu / UI_WIDTH), shape) * amp / 32768;
        if (x) cv_line((int32_t)x - 1, prev, (int32_t)x, y, c);
        prev = y;
    }
    for (uint32_t i = 0; i < NCH; i++) {
        uint32_t ph = lfo_ph_pub + i * 0x55555555u;
        int32_t x = (int32_t)((ph >> 16) * UI_WIDTH >> 16);
        cv_disc(x, mid - lfo_shape_at(ph, shape) * amp / 32768, 3, ch_colour[i]);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- ARP: the held notes as a row of steps, the one sounding lit */
static void draw_arp_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint32_t n = held_n, oct = pat.v[PR_ARP_OCT], len = n * oct;
    if (!pat.v[PR_ARP_ON]) cv_text(0, 20, &UI_SMALL, "ARP: START (THEN HOLD KEYS)", C_GREEN, C_BG);
    else if (!n) cv_text(0, 20, &UI_SMALL, pat.v[PR_ARP_ON] == ARP_LATCH ? "PLAY KEYS: THEY KEEP PLAYING" : "HOLD SOME KEYS", C_OFF, C_BG);
    else {
        if (len > 24u) len = 24u;
        int32_t cw = (int32_t)UI_WIDTH / (int32_t)(len ? len : 1u);
        if (cw > 24) cw = 24;
        int32_t lo = 999, hi = -999;
        for (uint32_t i = 0; i < n; i++) { if (held_note[i] < lo) lo = held_note[i]; if (held_note[i] > hi) hi = held_note[i]; }
        hi += 12 * ((int32_t)oct - 1);
        uint8_t srt[HELD_MAX];
        for (uint32_t i = 0; i < n; i++) srt[i] = held_note[i];
        if (pat.v[PR_ARP_PAT] != AP_ORDER)
            for (uint32_t i = 1; i < n; i++) { uint8_t t = srt[i]; int32_t j = (int32_t)i - 1; while (j >= 0 && srt[j] > t) { srt[j + 1] = srt[j]; j--; } srt[j + 1] = t; }
        for (uint32_t i = 0; i < len; i++) {
            int32_t note = srt[i % n] + 12 * (int32_t)(i / n);
            int32_t y = PIC_H - 8 - (note - lo) * (PIC_H - 16) / (hi - lo ? hi - lo : 1);
            uint8_t cur = arp_step_pub == (int32_t)i;
            cv_rect((int32_t)i * cw + 1, y, cw - 2, 5, cur ? C_INK : C_GREEN_DIM);
        }
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- SEQ: the steps on top, the motion lanes under them (each a line in its channel's colour, or green) */
static uint16_t lane_colour(uint8_t id) { return id < PR_TAME ? ch_colour[id % 3u] : C_GREEN; }
static void draw_seq_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t ntop = 0, nh = 30;
    if (!seq.n) {
        cv_text(0, 2, &UI_SMALL, rec_on ? "PLAY NOTES, ONE BY ONE" : "NOTES: REC, THEN KEYS", rec_on ? C_GREEN : C_OFF, C_BG);
        if (!lanes_used()) cv_text(0, 16, &UI_SMALL, "MOTION: PLAY, REC, TURN KNOBS", C_OFF, C_BG);
    } else {
        int32_t lo = 127, hi = 0;
        for (uint32_t i = 0; i < seq.n; i++) if (seq.note[i]) { if (seq.note[i] < lo) lo = seq.note[i]; if (seq.note[i] > hi) hi = seq.note[i]; }
        uint32_t shown = (seq.n + 7u) & ~7u;
        int32_t cw = (int32_t)UI_WIDTH / (int32_t)shown;
        for (uint32_t i = 0; i < shown; i++) {
            int32_t x = (int32_t)i * cw;
            uint8_t cur = seq_step_pub == (int32_t)i;
            if (i >= seq.n) { cv_rect(x + 1, ntop + nh - 2, cw - 2, 1, C_RULE); continue; }
            if (!seq.note[i]) { cv_rect(x + 1, ntop + nh - 2, cw - 2, 2, cur ? C_INK : C_OFF); continue; }
            int32_t y = ntop + nh - 7 - (seq.note[i] - lo) * (nh - 10) / (hi - lo ? hi - lo : 1);
            cv_rect(x + 1, y, cw - 2, 4, cur ? C_INK : C_GREEN);
        }
    }
    /* the lanes */
    int32_t ly = 34, lh = 28, W = (int32_t)UI_WIDTH;
    cv_rect(0, ly - 2, W, 1, C_RULE);
    for (uint32_t i = 0; i < LANES; i++) {
        if (lane[i].id == 0xFF) continue;
        const pdef_t *d = &pdef[lane[i].id];
        int32_t span = d->hi - d->lo ? d->hi - d->lo : 1, prev = 0;
        uint16_t c = lane[i].suspended ? C_INK_DIM : lane_colour(lane[i].id);
        for (int32_t x = 0; x < W; x++) {
            uint32_t k = (uint32_t)x * PTS / (uint32_t)W;
            int32_t y = ly + lh - 1 - (lane[i].pt[k] - d->lo) * (lh - 2) / span;
            if (x) cv_line(x - 1, prev, x, y, c);
            prev = y;
        }
    }
    int32_t pos = motion_pos();
    if (pos >= 0 && lanes_used()) cv_rect(pos * W / (int32_t)(PTS * 256u), ly, 1, lh, C_INK);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_seq_rows(void)
{
    char v[16];
    ui_row(0, "RATE", seq_rate_names[seqset.rate % 3u], C_GREEN);
    fmt(v, seqset.gate, "%");
    ui_row(1, "GATE", v, C_GREEN);
    fmt(v, seq.n, seq.n == 1u ? " STEP" : " STEPS");
    ui_row(2, "LENGTH", seq.n ? v : "2 BARS", C_GREEN);
    ui_row(3, "MOTION", motion_names[seqset.motion % MOTION_SPEEDS], lanes_used() ? C_GREEN : C_OFF);
}

/* --- GLO: the key, its scale on a keyboard */
static void draw_glo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t x = cv_text(0, 0, &UI_LARGE, pc_names[set.key % 12u], C_GREEN, C_BG);
    cv_text(x + 8, 1, &UI_SMALL, scales[scale_now.scale].name, C_INK, C_BG);
    char b[32];
    char *p = put_str(b, xpose_to_names[set.xpose_to % XPOSE_TOS]);
    p = put_str(p, " ");
    if (xpose_steps) put_num(p, xpose_steps, 1); else put_str(p, "0");
    cv_text(x + 8, 13, &UI_SMALL, b, xpose_steps ? C_GREEN : C_OFF, C_BG);
    static const uint8_t white[7] = {0, 2, 4, 5, 7, 9, 11}, black[5] = {1, 3, 6, 8, 10};
    static const uint8_t black_at[5] = {1, 2, 4, 5, 6};
    int32_t ww = 14, y = 26, kh = 34;
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 7u; i++) {
            int32_t kx = (int32_t)(o * 7u + i) * (ww + 1);
            uint8_t in = scale_contains(white[i]), root = white[i] == set.key % 12u;
            cv_rect(kx, y, ww, kh, root ? C_GREEN : in ? C_INK : C_INK_DIM);
        }
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 5u; i++) {
            int32_t kx = (int32_t)(o * 7u + black_at[i]) * (ww + 1) - 5;
            uint8_t in = scale_contains(black[i]), root = black[i] == set.key % 12u;
            cv_rect(kx, y, 9, 20, C_BG);
            cv_rect(kx + 1, y, 7, 19, root ? C_GREEN : in ? ch_colour[1] : C_GRAPH);
        }
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_glo_rows(void)
{
    char v[16];
    if (glo_page2) {
        if (set.ch) fmt(v, set.ch, "");
        ui_row(0, "MIDI CH", set.ch ? v : "OMNI", C_INK);
        ui_row(1, "SYNC", set.sync_int ? "INTERNAL" : "AUTO", C_INK);
        ui_row(2, "TRANSPOSE", xpose_to_names[set.xpose_to % XPOSE_TOS], C_GREEN);
        put_num(v, xpose_steps, 1);
        ui_row(3, "STEPS", xpose_steps ? v : "0", xpose_steps ? C_GREEN : C_INK);
        return;
    }
    ui_row(0, "KEY", pc_names[set.key % 12u], C_GREEN);
    const char *sn = scales[scale_now.scale].name;
    uint32_t len = 0;
    while (sn[len]) len++;
    ui_row(1, len > 12u ? "" : "SCALE", sn, C_INK);   /* (a long name takes the whole row) */
    fmt(v, (int32_t)bpm_now(), clk_ext() ? " MIDI" : " BPM");
    ui_row(2, "TEMPO", v, C_INK);
    put_num(v, set.octave, 1);
    ui_row(3, "OCTAVE", set.octave ? v : "0", C_INK);
}

/* ------------------------------------------------------------------------------------- knobs and keys */
static int32_t step_clamp(int32_t v, int32_t d, int32_t lo, int32_t hi)
{
    v += d;
    return v < lo ? lo : v > hi ? hi : v;
}

static void param_turn(uint8_t id, int32_t d)   /* a knob on a setting of the sound: the motion lanes hear it */
{
    if (!d || id >= NPARAM) return;
    uint8_t before = pat.v[id];
    if (id >= PR_PITCH && id < PR_SHARP) {      /* PITCH: walk the scale */
        int32_t step = scale_note_step(before) + d;
        int32_t note = (int32_t)scale_step_note(step);
        while (note < pdef[id].lo) note = (int32_t)scale_step_note(++step);
        while (note > pdef[id].hi) note = (int32_t)scale_step_note(--step);
        pat.v[id] = (uint8_t)note;
    } else pat.v[id] = (uint8_t)step_clamp(before, d * pdef[id].step, pdef[id].lo, pdef[id].hi);
    if (id == PR_LFO_DEPTH && d > 0) pat.v[PR_LFO_ON] = 1;
    motion_touch(id, before);
}

static int8_t knob_param(uint8_t page, uint32_t k)   /* the setting a knob turns on a page (-1: not a sound's) */
{
    switch (page) {
    case P_HOME: return (int8_t)(k < 3u ? PR_FB + k : PR_TAME);
    case P_FX: return (int8_t)(PR_ECHO_TIME + k);
    case P_EDIT: return (int8_t)(edit_page2 ? (k == 0 ? PR_KEYS : k == 1 ? PR_GLIDE : k == 2 ? PR_SPREAD : PR_LEVEL) : PR_PITCH + k * 3u + sel);
    case P_ENV: return (int8_t)(PR_ATK + k);
    case P_LFO: return (int8_t)(PR_LFO_TGT + k);
    case P_ARP: return (int8_t)(PR_ARP_PAT + k);
    default: return -1;
    }
}

static void edit_page(uint8_t page, const int32_t s[4])
{
    for (uint32_t k = 0; k < 4u; k++) {
        if (!s[k]) continue;
        int8_t id = knob_param(page, k);
        if (id >= 0) { param_turn((uint8_t)id, s[k]); continue; }
        if (page == P_SEQ) {
            if (k == 0) seqset.rate = (uint8_t)step_clamp(seqset.rate, s[k], 0, 2);
            if (k == 1) seqset.gate = (uint8_t)step_clamp(seqset.gate, s[k] * 5, 5, 100);
            if (k == 2 && seq.n) seq.n = (uint8_t)step_clamp(seq.n, s[k], 1, SEQ_MAX);
            if (k == 3) seqset.motion = (uint8_t)step_clamp(seqset.motion, s[k], 0, MOTION_SPEEDS - 1);
        } else if (glo_page2) {
            if (k == 0) { set.ch = (uint8_t)step_clamp(set.ch, s[k], 0, 16); midi_ch = set.ch; }
            if (k == 1) { set.sync_int = s[k] > 0; clock_set_sync(set.sync_int); }
            if (k == 2) { set.xpose_to = (uint8_t)step_clamp(set.xpose_to, s[k], 0, XPOSE_TOS - 1); held_publish(); }
            if (k == 3) { xpose_steps = step_clamp(xpose_steps, s[k], -21, 21); held_publish(); }
        } else {
            if (k == 0) { set.key = (uint8_t)((set.key + 120 + s[k]) % 12); scale_apply(); held_publish(); }
            if (k == 1) { set.scale = (uint8_t)(((int32_t)set.scale + (int32_t)SCALE_COUNT * 4 + s[k]) % (int32_t)SCALE_COUNT); scale_apply(); held_publish(); }
            if (k == 2) { set.tempo = (uint8_t)step_clamp(set.tempo, s[k], 40, 240); clk_tempo = set.tempo; }
            if (k == 3) set.octave = (int8_t)step_clamp(set.octave, s[k], -2, 2);
            if (k <= 1) for (uint32_t i = 0; i < NCH; i++) pitch_sent[i] = 0xFF;   /* (the bands into the new scale) */
        }
    }
}

static uint8_t button_page(uint32_t button)
{
    switch (button) {
    case BTN_HOME: return P_HOME;
    case BTN_FX: return P_FX;
    case BTN_EDIT: return P_EDIT;
    case BTN_ENV: return P_ENV;
    case BTN_LFO: return P_LFO;
    case BTN_ARP: return P_ARP;
    case BTN_SEQ: return P_SEQ;
    case BTN_GLO: return P_GLO;
    default: return 0xFF;
    }
}

static const char *page_title(uint8_t page, char *b)
{
    switch (page) {
    case P_HOME: return "LARSEN";
    case P_FX: return "ECHO";
    case P_EDIT:
        if (edit_page2) return "EDIT  KEYS";
        put_num(put_str(b, "EDIT  CH "), sel + 1, 0);
        return b;
    case P_ENV: return "ENV";
    case P_LFO: return pat.v[PR_LFO_ON] ? "LFO  ON" : "LFO  OFF";
    case P_ARP: return pat.v[PR_ARP_ON] == ARP_LATCH ? "ARP  LATCH" : pat.v[PR_ARP_ON] ? "ARP  ON" : "ARP  OFF";
    case P_SEQ: return rec_on ? "SEQ  REC" : clk_run ? "SEQ  >" : "SEQ";
    default: return glo_page2 ? "GLO  2" : "GLO";
    }
}

static uint16_t title_colour(uint8_t page)
{
    switch (page) {
    case P_HOME: return C_GREEN;
    case P_EDIT: return edit_page2 ? C_GREEN : ch_colour[sel];
    case P_SEQ: return rec_on ? C_RED : C_INK;
    default: return C_INK;
    }
}

static void draw_footer(uint8_t page)
{
    switch (page) {
    case P_HOME: ui_footer(hold_on ? "HOLD ON   HOLD SEL: OFF" : "50: THE EDGE   SEL: KICK", hold_on ? C_AMBER : C_OFF); break;
    case P_FX: ui_footer("RETURN: THE ECHO INTO THE DESK", C_OFF); break;
    case P_EDIT: ui_footer(edit_page2 ? "EDIT: THE CHANNEL'S EQ" : "SELECT: CHANNEL  EDIT: KEYS", C_OFF); break;
    case P_ENV: ui_footer("FLOOR 100: A DRONE", C_OFF); break;
    case P_LFO: ui_footer("LFO: ON / OFF", C_OFF); break;
    case P_ARP: ui_footer(pat.v[PR_ARP_ON] == ARP_LATCH ? "ARP: OFF" : pat.v[PR_ARP_ON] ? "ARP: LATCH" : "ARP: ON", C_OFF); break;
    case P_SEQ:
        ui_footer(rec_on ? (clk_run ? "TURN KNOBS: MOTION" : "REC: DONE   SEL: A REST") :
                  seq.n || lanes_used() ? "PLAY, THEN REC: KNOBS" : "REC: RECORD NOTES", rec_on ? C_RED : C_OFF);
        break;
    default: ui_footer(glo_page2 ? "KEYS: TRANSPOSE  GLO: KEY" : "KEYS: TRANSPOSE  GLO: MORE", C_OFF); break;
    }
}

#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
static uint32_t page_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(sel); MIX(edit_page2);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    switch (page) {
    case P_HOME: case P_EDIT:
        for (uint32_t i = 0; i < NCH; i++) { MIX(ch_lev_pub[i] >> 9); MIX(ch_gain_pub[i] >> 7); MIX(ch_period_pub[i] >> 6); MIX(ch_target_pub[i]); }
        MIX(ch_gate_pub);
        break;
    case P_LFO: MIX(lfo_ph_pub >> 25); break;
    case P_ARP: MIX(held_seq); MIX(arp_step_pub); break;
    case P_SEQ:
        MIX(seq.n); MIX(seq_step_pub); MIX(rec_on); for (uint32_t i = 0; i < seq.n; i++) MIX(seq.note[i]);
        MIX(motion_pos() >> 8);
        for (uint32_t i = 0; i < LANES; i++) { MIX(lane[i].id); MIX(lane[i].suspended); if (lane[i].id != 0xFF) for (uint32_t k = 0; k < PTS; k++) MIX(lane[i].pt[k]); }
        break;
    default: MIX(set.key); MIX(set.scale); MIX(xpose_steps); MIX(set.xpose_to); break;
    }
    return h;
}

static uint32_t row_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(edit_page2); MIX(glo_page2); MIX(sel);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    if (page == P_SEQ) { MIX(seqset.rate); MIX(seqset.gate); MIX(seq.n); MIX(seqset.motion); MIX(lanes_used()); }
    if (page == P_GLO) { MIX(xpose_steps); MIX(set.xpose_to); MIX(set.key); MIX(set.scale); MIX(set.tempo); MIX(set.octave); MIX(set.ch); MIX(set.sync_int); MIX(bpm_now()); MIX(clk_ext()); }
    return h;
}
#undef MIX

static void draw_page(uint8_t page, uint8_t whole)
{
    switch (page) {
    case P_HOME: draw_home_pic(); if (whole) draw_home_rows(); break;
    case P_FX: draw_fx_pic(); if (whole) draw_fx_rows(); break;
    case P_EDIT: draw_edit_pic(); if (whole) draw_edit_rows(); break;
    case P_ENV: draw_env_pic(); if (whole) draw_env_rows(); break;
    case P_LFO: draw_lfo_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_LFO_TGT + k), C_INK); break;
    case P_ARP: draw_arp_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_ARP_PAT + k), C_GREEN); break;
    case P_SEQ: draw_seq_pic(); if (whole) draw_seq_rows(); break;
    default: draw_glo_pic(); if (whole) draw_glo_rows(); break;
    }
}

static uint32_t idle_ok;
static void app_idle(void) { if (idle_ok) midi_poll(1); }

/* ----------------------------------------------------------------------------------------------- the loop */
#define NBTN 18u
static void app_main(void)
{
    uint32_t held_since[NBTN] = {0};
    uint32_t long_done = 0, was_on_page = 0;
    uint8_t page = P_HOME, drawn_page = 0xFF;
    uint32_t played = 0;                        /* the keys that sound (not the ones that transposed) */
    int32_t xpose_note = -1;
    uint32_t prev_keys = 0, drawn_state = 0, drawn_rows = 0, drawn_footer = ~0u, title_state = ~0u, drawn_line = ~0u;
    static char msg[48];
#if !BOARD_SMK37
    uint8_t battery_drawn = UINT8_MAX;
#endif

    if (settings_load(&set, sizeof set) || set.ver != SET_VER) {
        set.ver = SET_VER; set.ch = 0; set.sync_int = 0; set.tempo = 100; set.key = 0; set.scale = 1; set.octave = 0;
    }
    if (set.ch > 16u) set.ch = 0;
    if (set.tempo < 40u || set.tempo > 240u) set.tempo = 100;
    if (set.key > 11u) set.key = 0;
    if (set.scale >= SCALE_COUNT) set.scale = 1;
    if (set.octave < -2 || set.octave > 2) set.octave = 0;
    if (set.xpose_to >= XPOSE_TOS) set.xpose_to = XT_BOTH;
    set.sync_int &= 1u;
    midi_ch = set.ch;
    clk_tempo = set.tempo;
    clock_set_sync(set.sync_int);
    scale_apply();
    presets_init();
    preset_load(0);
    sound_publish();

    draw_boot_logo();
    uint32_t boot_started = fm1_ms;
    for (;;) {
        if (mirror_poll()) drawn_page = 0xFF;
        if (backup_poll()) { platform_poll(); continue; }
        platform_poll();
        clock_poll();
        uint32_t now = fm1_ms, rel;
        uint32_t b = fm1_input_edges(&rel);
        uint32_t held_b = fm1_in.buttons;

        /* ---- buttons: pages on press; holds; taps on release */
        for (uint32_t i = 0; i < NBTN; i++) {
            uint32_t bit = 1u << i;
            if (b & bit) {
                held_since[i] = now;
                long_done &= ~bit;
                uint8_t to = button_page(i);
                if (to != 0xFF) {
                    if (page == to) was_on_page |= bit; else was_on_page &= ~bit;
                    page = to;
                }
                if (i == BTN_OCT_DOWN || i == BTN_OCT_UP) {
                    set.octave = (int8_t)step_clamp(set.octave, i == BTN_OCT_UP ? 1 : -1, -2, 2);
                    char *p = put_str(msg, "OCTAVE ");
                    if (set.octave) put_num(p, set.octave, 1); else put_str(p, "0");
                    say(msg);
                }
            }
            if ((held_b & bit) && !(long_done & bit) && now - held_since[i] >= LONG_MS && !(b & bit)) {
                if (i == BTN_SEQ && page == P_SEQ) { long_done |= bit; seq.n = 0; say("SEQ NOTES CLEARED"); }
                if (i == BTN_REC) { long_done |= bit; motion_clear(); say("MOTION CLEARED"); }
                if (i == BTN_SEL) {
                    long_done |= bit;
                    hold_on = !hold_on;
                    say(hold_on ? "HOLD: THE CHANNELS STAY OPEN" : "HOLD OFF");
                }
            }
            if ((rel & bit) && !(long_done & bit)) {
                if (i == BTN_EDIT && (was_on_page & bit)) edit_page2 = !edit_page2;
                if (i == BTN_GLO && (was_on_page & bit)) glo_page2 = !glo_page2;
                if (i == BTN_LFO && (was_on_page & bit)) { pat.v[PR_LFO_ON] = !pat.v[PR_LFO_ON]; say(pat.v[PR_LFO_ON] ? "LFO ON" : "LFO OFF"); }
                if (i == BTN_ARP && (was_on_page & bit)) {   /* OFF > ON > LATCH > OFF */
                    uint8_t next = (uint8_t)((pat.v[PR_ARP_ON] + 1u) % 3u);
                    if (next == ARP_LATCH) {                /* (the keys held now stay) */
                        arp_fingers = 0;
                        for (uint32_t k = 0; k < 27u; k++) arp_fingers += (uint8_t)(fm1_in.notes >> k & 1u);
                    }
                    else all_off();
                    pat.v[PR_ARP_ON] = next;
                    say(next == ARP_LATCH ? "ARP LATCH: THE NOTES STAY" : next ? "ARP ON" : "ARP OFF");
                }
                if (i == BTN_PLAY) clock_toggle();
                if (i == BTN_REC) {
                    rec_on = !rec_on;
                    rec_fresh = rec_on && !clk_run;
                    if (rec_on) page = P_SEQ;
                    say(rec_on ? (clk_run ? "REC: TURN KNOBS, PLAY KEYS" : "REC: PLAY THE NOTES") : "RECORDED");
                }
                if (i == BTN_SEL) {
                    if (rec_on && !clk_run) { seq_record(0); say("A REST"); }
                    else { ev_send(EV_KICK, 0, 0); say("KICK"); }
                }
            }
        }
        if (b & (1u << BTN_SAVE)) {             /* SAVE: the sound into a USER slot, and the settings */
            uint8_t slot = preset >= FACTORY ? preset : last_user;
            store.user[slot - FACTORY] = pat;
            store.magic = PRESET_MAGIC;
            note_send(2, 0, 0, 0);
            int ok = blob_save(PRESET_BLOB, &store, sizeof store) >= 0;
            settings_save(&set, sizeof set);
            preset = last_user = slot;
            char *p = put_str(msg, ok ? "SAVED TO " : "COULD NOT SAVE ");
            preset_name(slot, p);
            say(msg);
        }

        /* ---- encoders: SELECT the channel; ALGORITHM the routing; PRESETS a sound */
        int32_t e = fm1_enc_take(ENC_SELECT);
        if (e) {
            sel = (uint8_t)step_clamp(sel, e, 0, NCH - 1);
            put_num(put_str(msg, "CHANNEL "), sel + 1, 0);
            say(msg);
        }
        e = fm1_enc_take(ENC_ALGORITHM);
        if (e) {
            param_turn(PR_ROUTE, e);
            put_str(put_str(msg, "ROUTING: "), route_names[pat.v[PR_ROUTE] % ROUTES]);
            say(msg);
        }
        e = fm1_enc_take(ENC_PRESETS);
        if (e) {
            all_off();
            preset_load((uint8_t)step_clamp(preset, e, 0, FACTORY + USERS - 1));
            preset_name(preset, msg);
            say(msg);
        }
        int32_t steps[4];
        for (uint32_t k = 0; k < 4; k++) steps[k] = fm1_enc_take(ENC_KNOB1 + k);
        if (steps[0] || steps[1] || steps[2] || steps[3]) edit_page(page, steps);

        /* ---- the keys: a note each, the scale in it */
        uint32_t keys = fm1_in.notes, down = keys & ~prev_keys, up = prev_keys & ~keys;
        prev_keys = keys;
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t note = lowest_note() + (int32_t)k;
            if ((up >> k & 1u) && (played >> k & 1u)) { play(0, (uint8_t)note); played &= ~(1u << k); }
            if (!(down >> k & 1u)) continue;
            if (page == P_GLO) {                /* GLO: the keys TRANSPOSE the SEQ and / or the ARP */
                xpose_steps = scale_note_step(note) - scale_note_step(lowest_note() + 7);
                xpose_note = note;
                held_publish();
                char *p = put_str(msg, "TRANSPOSE ");
                p = put_str(p, xpose_to_names[set.xpose_to % XPOSE_TOS]);
                *p++ = ' ';
                if (xpose_steps) put_num(p, xpose_steps, 1); else put_str(p, "0");
                say(msg);
                continue;
            }
            play(1, (uint8_t)note);
            played |= 1u << k;
        }

        midi_poll(0);
        motion_poll(now);
        sound_publish();
        if (message && now - message_at > 1500u) message = 0;

        /* ---- LEDs: the keys held lit; the scale's notes glow */
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t n = lowest_note() + (int32_t)k, pc = (n + 1200) % 12;
            fm1_led_key(KEY_LED(k), page == P_GLO ? (xpose_note < 0 ? k == 7u : n == xpose_note) && xpose_steps == scale_note_step(n) - scale_note_step(lowest_note() + 7) : keys >> k & 1u);
            fm1_led_key_glow(KEY_LED(k), scale_contains((uint8_t)pc));
        }
        static uint32_t beat_seen, beat_t;
        if (clk_ui_beat != beat_seen) { beat_seen = clk_ui_beat; beat_t = now; }
        int32_t loudest = 0;
        for (uint32_t i = 0; i < NCH; i++) if (ch_lev_pub[i] > loudest) loudest = ch_lev_pub[i];
        fm1_led_key(BTN_FX, page == P_FX);
        fm1_led_key_glow(BTN_FX, pat.v[PR_ECHO_MIX] || pat.v[PR_ECHO_RET]);
        fm1_led_key(BTN_SEL, hold_on || (message && message[0] == 'K' && now - message_at < 120u));
        fm1_led_key(BTN_OCT_UP, set.octave > 0);
        fm1_led_key(BTN_OCT_DOWN, set.octave < 0);
        fm1_led_key(BTN_PLAY, clk_run && now - beat_t > 90u);
        fm1_led_key(BTN_REC, rec_on && (now / 300u) % 2u == 0);
        fm1_led_key_glow(BTN_REC, lanes_used() != 0);
        fm1_led_key(BTN_HOME, page == P_HOME || (loudest > 24000 && (now / 100u) % 2u == 0));
        fm1_led_key(BTN_SEQ, page == P_SEQ);
        fm1_led_key_glow(BTN_SEQ, seq.n != 0);
        fm1_led_key(BTN_EDIT, page == P_EDIT);
        fm1_led_key(BTN_ENV, page == P_ENV);
        fm1_led_key(BTN_LFO, page == P_LFO);
        fm1_led_key_glow(BTN_LFO, pat.v[PR_LFO_ON] && pat.v[PR_LFO_DEPTH]);
        fm1_led_key(BTN_ARP, page == P_ARP);
        fm1_led_key_glow(BTN_ARP, pat.v[PR_ARP_ON]);
        fm1_led_key(BTN_GLO, page == P_GLO);
        fm1_led_key(BTN_SAVE, message && message == msg && now - message_at < 1500u && preset >= FACTORY);

        /* ---- the screen */
        if (drawn_page == 0xFF && now - boot_started < BOOT_LOGO_MS && !b && !keys) continue;
        idle_ok = 1;
        uint8_t whole = page != drawn_page;
        if (whole) {
            lcd_fill(0, 0, 240, 240, C_BG);
            ui_divider(40, C_RULE);
            ui_divider(211, C_RULE);
            drawn_page = page;
            drawn_footer = drawn_line = title_state = ~0u;
#if !BOARD_SMK37
            battery_drawn = UINT8_MAX - 1u;
#endif
        }
        char tb[32];
        const char *title = page_title(page, tb);
        uint32_t ts = 2166136261u;
        for (const char *c = title; *c; c++) ts = (ts ^ (uint8_t)*c) * 16777619u;
        ts ^= (uint32_t)page << 24 ^ (uint32_t)title_colour(page) * 31u;
        if (ts != title_state) {
            lcd_fill(UI_LEFT, 10, UI_WIDTH - UI_BATTERY_WIDTH - 4u, 26, C_BG);
            ui_text(UI_LEFT, 13, UI_WIDTH - UI_BATTERY_WIDTH - 8u, &UI_LARGE, title, title_colour(page), 0);
            title_state = ts;
        }
        uint32_t ls = (uint32_t)(out_lev_pub >> 9) ^ (uint32_t)preset << 12 ^ (uint32_t)pat.v[PR_ROUTE] << 17 ^
                      (uint32_t)hold_on << 21 ^ (uint32_t)(lim_pub < 30000) << 22 ^ (uint32_t)page << 26;
        if (ls != drawn_line) { draw_sound_line(); drawn_line = ls; }
        uint32_t ps = page_state(page), rs = row_state(page);
        if (whole || ps != drawn_state || rs != drawn_rows) {
            draw_page(page, whole || rs != drawn_rows);
            drawn_state = ps;
            drawn_rows = rs;
        }
        uint32_t fs = (uint32_t)(uintptr_t)message ^ message_at * 31u ^ (uint32_t)page << 3 ^ (uint32_t)pat.v[PR_ARP_ON] << 9 ^
                      (uint32_t)rec_on << 10 ^ (uint32_t)edit_page2 << 11 ^ (uint32_t)glo_page2 << 12 ^ (uint32_t)hold_on << 13 ^
                      (uint32_t)clk_run << 14 ^ (uint32_t)(seq.n != 0) << 16 ^ lanes_used() << 17;
        if (fs != drawn_footer) {
            if (message) ui_footer(message, C_INK); else draw_footer(page);
            drawn_footer = fs;
        }
#if !BOARD_SMK37
        uint8_t battery_level = read_battery_level(now);
        if (battery_drawn != battery_level) { draw_battery(battery_level); battery_drawn = battery_level; }
#endif
        idle_ok = 0;
    }
}

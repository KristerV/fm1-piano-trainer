/* SPDX-License-Identifier: GPL-3.0-only */
/* PIANO TRAINER: a learning app for kids on top of Felucca's sound engines. It owns the screen, the
 * buttons, the knobs, the keys and their LEDs; Felucca still makes the sound (tracks 1 and 2) and runs the
 * audio, the LEDs' scan and the rest underneath.
 *
 *   Rule 1   KNOB 1..4 always edit the four coloured squares along the bottom of the screen.
 *   Rule 2   simple enough for a kid: one big thing on the screen, the keys to play light up.
 *   Rule 3   each of the 14 buttons is a game. The top row: FX = game 1, SCL = game 2, ENV.. GLO later.
 *
 *   Game 1 EXPLORE   KEY (the keys of that key light up, its root brightest), SOUND, STYLE (ONE note, the
 *                    key's CHORD, or ARP: the chord one note at a time, bottom to top), SPEED (the ARP).
 *                    OCT- / OCT+ move the sound an octave (both: back to the middle).
 *   Game 2 SONGS     SONG, SOUND, SPEED, MODE: WATCH (the song plays itself, its keys light as they sound),
 *                    WAIT (the next key lights and the song waits for it), BEAT (the next key lights at once,
 *                    a click keeps the time: play it on its beat). PLAY starts and stops.
 *
 * Where the work happens: the keys and the song's clock in the audio ISR (seq.c calls trn_keys_hook from
 * keyboard_block and trn_block_hook from events_block while trn_on), so a key is judged on the block it
 * sounds in; the knobs, buttons, LEDs and the screen in the main loop (app_frame / app_input below, which
 * main.c and the browser build call in place of ui_input / ui_leds / ui_draw). */

#define TRN_RGB(r, g, b) ((uint16_t)((((r) & 0xF8u) << 8) | (((g) & 0xFCu) << 3) | ((uint32_t)(b) >> 3)))
#define TRN_KEY0 53u                 /* key 0 is F3 (MIDI 53), key 26 G5 */
#define TRN_NKEY 27u
#define TRN_VEL 100u
#define TRN_SHOW_NEXT 1              /* SONGS, BAND: the key after the one to play a faint glow (0: only the one to play) */
#define TRN_ME (&trk[0])             /* what the keys play */
#define TRN_GUIDE (&trk[1])          /* WATCH: the song playing itself (the same sound) */

enum { TG_EXPLORE, TG_SONGS, TG_BAND, TG_N };
enum { TS_ONE, TS_CHORD, TS_ARP, TS_N };
enum { TM_WATCH, TM_WAIT, TM_BEAT, TM_N };
enum { SS_STOP, SS_COUNT, SS_PLAY, SS_DONE };
enum { FB_NONE, FB_YES, FB_EARLY, FB_MISS, FB_OOPS, FB_TRY };

/* ------------------------------------------------------------ sounds --- */
typedef struct { const char *name; uint8_t engine, preset; } trn_inst_t;
static const trn_inst_t TRN_INST[] = {
    {"PIANO", 4, 0},     {"E-PIANO", 12, 0},  {"ORGAN", 7, 0},  {"FLUTE", 4, 2},   {"MARIMBA", 9, 1},
    {"BELLS", 12, 1},    {"HARP", 9, 8},      {"KALIMBA", 9, 4}, {"CHOIR", 5, 0},  {"STRINGS", 0, 11},
    {"SAX", 4, 3},       {"8-BIT", 3, 0},     {"SYNTH", 0, 0},  {"BRASS", 0, 9},
};
#define TRN_NINST (sizeof TRN_INST / sizeof TRN_INST[0])

/* ------------------------------------------------------------- songs --- */
/* A song: (MIDI note, length in sixteenths) pairs, note 0 a rest. One hand, one note at a time, every note
 * on the keys (F3 53 .. G5 79). All public domain melodies. */
static const uint8_t S_ROW[] = {                /* 6/8: an eighth is 2 */
    60,6, 60,6, 60,4, 62,2, 64,6,  64,4, 62,2, 64,4, 65,2, 67,12,
    72,2, 72,2, 72,2, 67,2, 67,2, 67,2, 64,2, 64,2, 64,2, 60,2, 60,2, 60,2,
    67,4, 65,2, 64,4, 62,2, 60,12,
};
static const uint8_t S_TWINKLE[] = {
    60,4, 60,4, 67,4, 67,4, 69,4, 69,4, 67,8,  65,4, 65,4, 64,4, 64,4, 62,4, 62,4, 60,8,
    67,4, 67,4, 65,4, 65,4, 64,4, 64,4, 62,8,  67,4, 67,4, 65,4, 65,4, 64,4, 64,4, 62,8,
    60,4, 60,4, 67,4, 67,4, 69,4, 69,4, 67,8,  65,4, 65,4, 64,4, 64,4, 62,4, 62,4, 60,8,
};
static const uint8_t S_MARY[] = {
    64,4, 62,4, 60,4, 62,4, 64,4, 64,4, 64,8,  62,4, 62,4, 62,8,  64,4, 67,4, 67,8,
    64,4, 62,4, 60,4, 62,4, 64,4, 64,4, 64,4, 64,4,  62,4, 62,4, 64,4, 62,4, 60,16,
};
static const uint8_t S_FRERE[] = {
    60,4, 62,4, 64,4, 60,4,  60,4, 62,4, 64,4, 60,4,  64,4, 65,4, 67,8,  64,4, 65,4, 67,8,
    67,2, 69,2, 67,2, 65,2, 64,4, 60,4,  67,2, 69,2, 67,2, 65,2, 64,4, 60,4,
    60,4, 55,4, 60,8,  60,4, 55,4, 60,8,
};
static const uint8_t S_JINGLE[] = {
    64,4, 64,4, 64,8,  64,4, 64,4, 64,8,  64,4, 67,4, 60,6, 62,2,  64,16,
    65,4, 65,4, 65,6, 65,2,  65,4, 64,4, 64,4, 64,2, 64,2,  64,4, 62,4, 62,4, 64,4,  62,8, 67,8,
    64,4, 64,4, 64,8,  64,4, 64,4, 64,8,  64,4, 67,4, 60,6, 62,2,  64,16,
    65,4, 65,4, 65,6, 65,2,  65,4, 64,4, 64,4, 64,2, 64,2,  67,4, 67,4, 65,4, 62,4,  60,16,
};
static const uint8_t S_ODE[] = {                /* Beethoven, Symphony No. 9 */
    64,4, 64,4, 65,4, 67,4,  67,4, 65,4, 64,4, 62,4,  60,4, 60,4, 62,4, 64,4,  64,6, 62,2, 62,8,
    64,4, 64,4, 65,4, 67,4,  67,4, 65,4, 64,4, 62,4,  60,4, 60,4, 62,4, 64,4,  62,6, 60,2, 60,8,
    62,4, 62,4, 64,4, 60,4,  62,4, 64,2, 65,2, 64,4, 60,4,  62,4, 64,2, 65,2, 64,4, 62,4,  60,4, 62,4, 55,8,
    64,4, 64,4, 65,4, 67,4,  67,4, 65,4, 64,4, 62,4,  60,4, 60,4, 62,4, 64,4,  62,6, 60,2, 60,8,
};
/* Beethoven, Fur Elise: the main section, the right hand (3/8, a bar is 6). The theme (bars 1-7 after the
 * pickup), twice, the bridge, the theme again. The bridge's E6 is past the top key: a rest */
#define ELISE_THEME \
    76,1, 75,1, 76,1, 71,1, 74,1, 72,1,  69,2, 0,1, 60,1, 64,1, 69,1,  71,2, 0,1, 64,1, 68,1, 71,1, \
    72,2, 0,1, 64,1, 76,1, 75,1,  76,1, 75,1, 76,1, 71,1, 74,1, 72,1,  69,2, 0,1, 60,1, 64,1, 69,1, \
    71,2, 0,1, 64,1, 72,1, 71,1,
static const uint8_t S_ELISE[] = {
    76,1, 75,1,                                                    /* pickup */
    ELISE_THEME  69,2, 0,2, 76,1, 75,1,                            /* first ending, the pickup again */
    ELISE_THEME  69,2, 0,1, 71,1, 72,1, 74,1,                      /* second ending: into the bridge */
    76,3, 67,1, 77,1, 76,1,  74,3, 65,1, 76,1, 74,1,  72,3, 64,1, 74,1, 72,1,
    71,2, 0,1, 64,1, 76,1, 0,1,  0,1, 76,1, 0,3, 75,1,  76,1, 0,2, 75,1, 76,1, 75,1,
    ELISE_THEME  69,6,                                             /* the end */
};
static const uint8_t S_KOROB[] = {              /* Korobeiniki, Russian folk song (in E minor) */
    71,4, 66,2, 67,2, 69,4, 67,2, 66,2,  64,4, 64,2, 67,2, 71,4, 69,2, 67,2,  66,6, 67,2, 69,4, 71,4,
    67,4, 64,4, 64,8,
    69,6, 72,2, 76,4, 74,2, 72,2,  71,6, 67,2, 71,4, 69,2, 67,2,  66,4, 66,2, 67,2, 69,4, 71,4,
    67,4, 64,4, 64,8,
};
/* tpq: a length's units in a quarter, 4 (sixteenths) or 12 (sixteenths and triplets: TRN_SONGT). A note may lie past the
 * keys: it lights an octave in, OCT+ / OCT- lights, and its key plays the true note (trn_shift) */
static const uint8_t S_MARIO[] = {             /* smb_over.mid, track 1 */
    76,2, 0,1, 76,2, 0,4, 76,2, 0,4, 72,2, 0,1, 76,2, 0,4, 79,2, 0,22,
    72,2, 0,7, 67,2, 0,7, 64,2, 0,7, 69,2, 0,4, 71,2, 0,4, 70,2, 0,1,
    69,2, 0,4, 67,2, 0,2, 76,2, 0,2, 79,2, 0,2, 81,2, 0,4, 77,2, 0,1,
    79,2, 0,4, 76,2, 0,4, 72,2, 0,1, 74,2, 0,1, 71,2, 0,7, 72,2, 0,7,
    67,2, 0,7, 64,2, 0,7, 69,2, 0,4, 71,2, 0,4, 70,2, 0,1, 69,2, 0,4,
    67,2, 0,2, 76,2, 0,2, 79,2, 0,2, 81,2, 0,4, 77,2, 0,1, 79,2, 0,4,
    76,2, 0,4, 72,2, 0,1, 74,2, 0,1, 71,2, 0,13, 79,2, 0,1, 78,2, 0,1,
    77,2, 0,1, 75,2, 0,4, 76,2, 0,4, 68,2, 0,1, 69,2, 0,1, 72,2, 0,4,
    69,2, 0,1, 72,2, 0,1, 74,2, 0,7, 79,2, 0,1, 78,2, 0,1, 77,2, 0,1,
    75,2, 0,4, 76,2, 0,4, 84,2, 0,4, 84,2, 0,1, 84,2, 0,16, 79,2, 0,1,
    78,2, 0,1, 77,2, 0,1, 75,2, 0,4, 76,2, 0,4, 68,2, 0,1, 69,2, 0,1,
    72,2, 0,4, 69,2, 0,1, 72,2, 0,1, 74,2,
};
static const uint8_t S_MARIO_3[] = {             /* smb3_ovr1.mid, track 1,4 */
    55,2, 0,6, 60,2, 0,2, 67,2, 0,6, 65,4, 0,8, 57,2, 0,2, 58,2, 0,6,
    59,10, 0,15, 79,3, 91,6, 0,26, 76,4, 0,8, 75,3, 0,1, 76,4, 0,16, 75,3,
    0,1, 76,4, 0,8, 69,4, 0,4, 72,4, 0,32, 76,4, 0,8, 75,3, 0,1, 76,4,
    0,4, 76,4, 0,4, 72,2, 0,6, 74,4, 0,52, 76,4, 0,8, 75,3, 0,1, 76,4,
    0,16, 75,3, 0,1, 76,4, 0,8, 69,4, 0,4, 72,4,
};
/* The metronome (the count-in, BEAT): a click every `beat` units (0: a quarter), `bar` clicks a bar (0: 4), the first
 * accented; the first downbeat `lead` units after the first note (a pickup: Fur Elise's E D#) */
typedef struct {
    const char *name;
    uint8_t root, minor, bpm, tpq, beat, bar, lead;
    const uint8_t *n;
    uint16_t len;
} trn_song_t;
#define TRN_SONG(name, root, minor, bpm, a) {name, root, minor, bpm, 4, 0, 0, 0, a, sizeof a / 2u}
#define TRN_SONGT(name, root, minor, bpm, tpq, a) {name, root, minor, bpm, tpq, 0, 0, 0, a, sizeof a / 2u}
#define TRN_SONGM(name, root, minor, bpm, tpq, beat, bar, lead, a) {name, root, minor, bpm, tpq, beat, bar, lead, a, \
                                                                    sizeof a / 2u}
static const trn_song_t TRN_SONGS[] = {
    TRN_SONGM("ROW YOUR BOAT", 0, 0, 100, 4, 6, 2, 0, S_ROW),     /* 6/8: two dotted quarters a bar */
    TRN_SONG("TWINKLE TWINKLE", 0, 0, 100, S_TWINKLE),
    TRN_SONG("MARY'S LAMB", 0, 0, 100, S_MARY),
    TRN_SONG("FRERE JACQUES", 0, 0, 100, S_FRERE),
    TRN_SONG("JINGLE BELLS", 0, 0, 120, S_JINGLE),
    TRN_SONG("ODE TO JOY", 0, 0, 100, S_ODE),
    TRN_SONGM("FUR ELISE", 9, 1, 60, 4, 2, 3, 2, S_ELISE),        /* 3/8, a pickup of two sixteenths */
    TRN_SONG("KOROBEINIKI", 4, 1, 120, S_KOROB),
    TRN_SONGT("MARIO", 0, 0, 80, 12, S_MARIO),
    TRN_SONGT("MARIO 3", 0, 0, 100, 12, S_MARIO_3),
};
#define TRN_NSONG (sizeof TRN_SONGS / sizeof TRN_SONGS[0])

/* ------------------------------------------------------------- state --- */
static const char *const TRN_NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const uint8_t TRN_SCALE[2][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}};   /* major, natural minor */
static const uint8_t TRN_WHITE[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
static const uint8_t TRN_BLACK[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
static const uint8_t TRN_BLACK_AFTER[11] = {0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14};   /* the white key it follows */

static struct {
    /* the main loop's (the ISR reads them) */
    uint8_t game, key, shape, mode, song;            /* key: root * 2 + minor */
    uint8_t sound[TG_N];
    int8_t oct;                                       /* game 1: -2 .. +2 */
    uint16_t speed[TG_N];                             /* game 1: the ARP's eighths, game 2: the song's quarters */
    uint8_t force, cheered, loaded[2];
    uint32_t msg_ms, sig[3];
    const char *msg;
    /* requests, main -> ISR (set 1 by the main loop, 0 by the ISR) */
    volatile uint8_t req_reset, req_start, req_stop;
    /* the ISR's (the main loop reads them) */
    volatile uint8_t state, fb;
    volatile uint16_t idx, hits, misses, total;
    volatile uint32_t sounding, fb_ms;
    volatile int32_t pos;                             /* the song's place: sixteenths Q16 (< 0: the count-in) */
    uint32_t acc;                                     /* the clock's remainder */
    uint16_t start16;                                 /* where note idx starts, in the song's units (tpq) */
    uint8_t g_on, g_note;                             /* WATCH: note idx started, the guide's sounding note */
    uint8_t kc[TRN_NKEY], kn[TRN_NKEY][3];            /* per key: the notes it started */
    uint8_t ktrk[TRN_NKEY];                           /* .. and on which track (BAND: the part's; else track 1) */
    uint8_t held[8], nheld;                           /* ARP: the keys down, the last on top */
    uint8_t arp_i, arp_note;
    uint32_t arp_acc;
} trn;
static uint8_t tb_loaded;                             /* the BAND song whose sounds the tracks have (+ 1, 0 none) */
static uint32_t trn_keynote(uint32_t note);

/* game 3 BAND, trainer_band.c (included at the end) */
static void tb_down(uint32_t k);
static void tb_block(uint32_t n);
static void tb_start(void);
static void tb_stop(void);
static void tb_load(void);
static void tb_input(const int32_t *s);
static void tb_play_button(void);
static void tb_leds(uint8_t *nl, uint8_t *nd, uint8_t *nb);
static void tb_draw_top(int msg);
static void tb_draw_keys(void);
static void tb_draw_squares(void);
static void tb_init(void);
static int tb_finale(void);

static uint32_t trn_root(void) { return trn.key >> 1; }
static uint32_t trn_minor(void) { return trn.key & 1u; }
static const trn_song_t *trn_cur_song(void) { return &TRN_SONGS[trn.song % TRN_NSONG]; }

/* the key's notes as pitch classes (bit 0 = C) */
static uint32_t trn_pcs(uint32_t root, uint32_t minor)
{
    uint32_t m = 0, i;
    for (i = 0; i < 7u; i++)
        m |= 1u << ((root + TRN_SCALE[minor][i]) % 12u);
    return m;
}

/* the physical key (0..26) a note sounds from, -1 none */
static int32_t trn_key_of(uint32_t note, int32_t oct)
{
    int32_t k = (int32_t)note - (int32_t)TRN_KEY0 - 12 * oct;
    return k >= 0 && k < (int32_t)TRN_NKEY ? k : -1;
}

/* ------------------------------------------------------ the ISR side --- */
static void trn_on_note(track_t *t, uint32_t note)
{
    if (note && note < 128u)
        trk_note_on(t, note, TRN_VEL);
}
static void trn_off_note(track_t *t, uint32_t note)
{
    if (note && note < 128u)
        trk_note_off(t, note);
}

/* the keys whose notes sound (bit k): what the keys started, the ARP's note, the guide's */
static void trn_sounding(void)
{
    uint32_t m = 0, k, i;
    int32_t oct = trn.game == TG_EXPLORE ? trn.oct : 0, b;
    if (trn.game == TG_BAND) {                       /* (its notes are the parts' sounds: the keys held) */
        for (k = 0; k < TRN_NKEY; k++)
            if (trn.kc[k])
                m |= 1u << k;
        trn.sounding = m;
        return;
    }
    for (k = 0; k < TRN_NKEY; k++)
        for (i = 0; i < trn.kc[k]; i++)
            if ((b = trn_key_of(trn.kn[k][i], oct)) >= 0)
                m |= 1u << b;
    if (trn.arp_note && (b = trn_key_of(trn.arp_note, oct)) >= 0)
        m |= 1u << b;
    if (trn.g_note && (b = trn_key_of(trn_keynote(trn.g_note), 0)) >= 0)
        m |= 1u << b;
    trn.sounding = m;
}

/* note's chord in the key: the key's own triad on it (C in C major: C E G, D: D F A), a major one for a
 * note outside the key */
static uint32_t trn_chord(uint32_t note, uint8_t *out)
{
    const uint8_t *sc = TRN_SCALE[trn_minor()];
    uint32_t pc = (note + 12u - trn_root()) % 12u, d, j;
    out[0] = (uint8_t)note;
    for (d = 0; d < 7u && sc[d] != pc; d++)
        ;
    if (d == 7u) {
        out[1] = (uint8_t)(note + 4u);
        out[2] = (uint8_t)(note + 7u);
        return 3;
    }
    for (j = 1; j < 3u; j++) {
        uint32_t e = d + 2u * j;
        out[j] = (uint8_t)(note + sc[e % 7u] + (e >= 7u ? 12u : 0u) - sc[d]);
    }
    return 3;
}

static void trn_arp_stop(void)
{
    if (trn.arp_note)
        trn_off_note(TRN_ME, trn.arp_note);
    trn.arp_note = 0;
}

static void trn_guide_off(void)
{
    if (trn.g_note)
        trn_off_note(TRN_GUIDE, trn.g_note);
    trn.g_note = 0;
}

/* everything quiet, nothing held (a game, a sound or a style changed) */
static void trn_all_off(void)
{
    uint32_t k, i;
    for (k = 0; k < TRN_NKEY; k++) {
        for (i = 0; i < trn.kc[k]; i++)
            trn_off_note(&trk[trn.ktrk[k] % NTRK], trn.kn[k][i]);
        trn.kc[k] = 0;
    }
    trn.nheld = 0;
    trn_arp_stop();
    trn_guide_off();
    tb_stop();
    trn.state = SS_STOP;
    trn.idx = 0;                                 /* (back to the top: the first key lights) */
    trn.start16 = 0;
    trn.fb = FB_NONE;
    trn_sounding();
}

/* note idx's length; skip the rests from idx on (WAIT, BEAT: the next note to play) */
static uint32_t trn_dur(uint32_t i) { return trn_cur_song()->n[2u * i + 1u]; }
static uint32_t trn_note(uint32_t i) { return trn_cur_song()->n[2u * i]; }
/* the song's units -> the clock's sixteenths, Q16 */
static int32_t trn_q16(uint32_t u) { return (int32_t)(u * 262144u / (trn_cur_song()->tpq ? trn_cur_song()->tpq : 4u)); }
/* the metronome: a click's length and the first downbeat on the clock (Q16 sixteenths), clicks a bar */
static int32_t trn_beat_q16(void) { const trn_song_t *s = trn_cur_song(); return trn_q16(s->beat ? s->beat : s->tpq ? s->tpq : 4u); }
static int32_t trn_lead_q16(void) { return trn_q16(trn_cur_song()->lead); }
static int32_t trn_bar(void) { return trn_cur_song()->bar ? trn_cur_song()->bar : 4; }
/* the octaves a note past the keys is moved in by (+ above G5, - below F3); the key it lights */
static int32_t trn_shift(uint32_t note)
{
    int32_t sh = 0;
    while (note && (int32_t)note - 12 * sh > 79)
        sh++;
    while (note && (int32_t)note - 12 * sh < 53)
        sh--;
    return sh;
}
static uint32_t trn_keynote(uint32_t note) { return note ? (uint32_t)((int32_t)note - 12 * trn_shift(note)) : 0u; }
/* the shift of the note to play now (the first one when stopped): the keys play that octave, OCT shows it */
static int32_t trn_cur_shift(void)
{
    const trn_song_t *s = trn_cur_song();
    uint32_t i = trn.state == SS_STOP ? 0u : trn.idx;
    if (trn.state == SS_DONE || trn.game != TG_SONGS)
        return 0;
    while (i < s->len && !trn_note(i))
        i++;
    return i < s->len ? trn_shift(trn_note(i)) : 0;
}
static void trn_next(void)
{
    trn.start16 = (uint16_t)(trn.start16 + trn_dur(trn.idx));
    trn.idx++;
}
static void trn_skip_rests(void)
{
    const trn_song_t *s = trn_cur_song();
    while (trn.idx < s->len && !trn_note(trn.idx))
        trn_next();
}
static void trn_done(void)
{
    trn_guide_off();
    trn.state = SS_DONE;
    trn_sounding();
}

static void trn_song_start(void)
{
    const trn_song_t *s = trn_cur_song();
    uint32_t i, n = 0;
    trn_guide_off();
    for (i = 0; i < s->len; i++)
        n += s->n[2u * i] != 0u;
    trn.total = (uint16_t)n;
    trn.hits = trn.misses = 0;
    trn.idx = 0;
    trn.start16 = 0;
    trn.g_on = 0;
    trn.acc = 0;
    trn.fb = FB_NONE;
    if (trn.mode != TM_WATCH)
        trn_skip_rests();
    if (trn.mode == TM_WAIT) {                       /* no clock: the song waits for every key */
        trn.pos = 0;
        trn.state = SS_PLAY;
    } else {                                         /* a bar's count-in, ending on the first downbeat */
        trn.pos = trn_lead_q16() - trn_bar() * trn_beat_q16();
        trn.state = SS_COUNT;
        click_req = 2;
    }
    trn_sounding();
}

static void trn_feedback(uint32_t fb)
{
    trn.fb = (uint8_t)fb;
    trn.fb_ms = fm1_ms;
}

/* how far from its moment a BEAT key still counts: ~150 ms, at most half the note (Q16 sixteenths) */
static int32_t trn_window(uint32_t i)
{
    int32_t w = (int32_t)trn.speed[TG_SONGS] * 655, h = trn_q16(trn_dur(i)) / 2;
    return w < h ? w : h;
}

/* a key down in SONGS: does it play the song's note? */
static void trn_judge(uint32_t note)
{
    const trn_song_t *s = trn_cur_song();
    if (trn.idx >= s->len || trn.mode == TM_WATCH || (trn.state != SS_PLAY && trn.state != SS_COUNT))
        return;
    if (note != trn_keynote(trn_note(trn.idx))) {
        if (trn.mode == TM_WAIT)
            trn.misses++;
        trn_feedback(trn.mode == TM_WAIT ? FB_TRY : FB_OOPS);
        return;
    }
    if (trn.mode == TM_BEAT && trn.pos < (trn_q16(trn.start16)) - trn_window(trn.idx)) {
        trn_feedback(FB_EARLY);                      /* the right key, before its time: it stays lit */
        return;
    }
    trn.hits++;
    trn_feedback(FB_YES);
    trn_next();
    trn_skip_rests();
    if (trn.idx >= s->len)
        trn_done();
}

static void trn_down(uint32_t k)
{
    uint32_t note = TRN_KEY0 + k, i, n;
    if (trn.game == TG_BAND) {
        tb_down(k);
        return;
    }
    trn.ktrk[k] = 0;
    if (trn.game == TG_SONGS) {                      /* (a note past the keys: its key plays the true octave) */
        uint32_t snd = (uint32_t)((int32_t)note + 12 * trn_cur_shift());
        trn.kn[k][0] = (uint8_t)snd;
        trn.kc[k] = 1;
        trn_on_note(TRN_ME, snd);
        trn_judge(note);
        trn_sounding();
        return;
    }
    note = (uint32_t)((int32_t)note + 12 * trn.oct);
    if (trn.shape == TS_ARP) {                       /* ARP: the newest key held plays, from its chord's root */
        uint32_t was = trn.nheld;
        if (trn.nheld == sizeof trn.held) {          /* (full: the oldest goes) */
            for (i = 1; i < trn.nheld; i++)
                trn.held[i - 1u] = trn.held[i];
            trn.nheld--;
        }
        trn.held[trn.nheld++] = (uint8_t)k;
        trn.arp_i = 0;
        if (!was)
            trn.arp_acc = ~0u >> 1;                  /* from silence: at once; else on the next step, in time */
        return;
    }
    n = trn.shape == TS_CHORD ? trn_chord(note, trn.kn[k]) : (trn.kn[k][0] = (uint8_t)note, 1u);
    trn.kc[k] = (uint8_t)n;
    for (i = 0; i < n; i++)
        trn_on_note(TRN_ME, trn.kn[k][i]);
    trn_sounding();
}

static void trn_up(uint32_t k)
{
    uint32_t i, j;
    for (i = 0; i < trn.kc[k]; i++)
        trn_off_note(&trk[trn.ktrk[k] % NTRK], trn.kn[k][i]);
    trn.kc[k] = 0;
    for (i = j = 0; i < trn.nheld; i++)
        if (trn.held[i] != k)
            trn.held[j++] = trn.held[i];
    if (j != trn.nheld) {                            /* (an older key let go changes nothing: the arp goes on as
                                                      * it was; the newest let go: the one before it, in step) */
        trn.nheld = (uint8_t)j;
        if (!j)
            trn_arp_stop();
    }
    trn_sounding();
}

/* seq.c keyboard_block (the audio ISR): the keys that changed */
static void trn_keys(uint32_t cur, uint32_t ch)
{
    uint32_t k;
    for (k = 0; k < TRN_NKEY; k++)
        if ((ch >> k) & 1u) {
            if ((cur >> k) & 1u)
                trn_down(k);
            else
                trn_up(k);
        }
}

/* ARP: the top key's chord, bottom to top, an eighth a note at SPEED */
static void trn_arp_block(uint32_t n)
{
    uint32_t step = FS * 30u / (trn.speed[TG_EXPLORE] ? trn.speed[TG_EXPLORE] : 120u);
    uint8_t ch[3];
    if (trn.shape != TS_ARP || !trn.nheld) {
        if (trn.arp_note) {
            trn_arp_stop();
            trn_sounding();
        }
        return;
    }
    trn.arp_acc += n;
    if (trn.arp_acc < step)
        return;
    trn.arp_acc = 0;
    trn_chord((uint32_t)((int32_t)(TRN_KEY0 + trn.held[trn.nheld - 1u]) + 12 * trn.oct), ch);
    trn_arp_stop();
    trn.arp_note = ch[trn.arp_i % 3u];
    trn.arp_i = (uint8_t)((trn.arp_i + 1u) % 3u);
    trn_on_note(TRN_ME, trn.arp_note);
    trn_sounding();
}

/* WATCH: the guide plays note idx from its start to 7/8 of it */
static void trn_watch_step(void)
{
    const trn_song_t *s = trn_cur_song();
    while (trn.idx < s->len) {
        int32_t st = trn_q16(trn.start16), d = trn_q16(trn_dur(trn.idx));
        if (trn.pos < st)
            break;
        if (!trn.g_on && trn.pos < st + d - d / 8) {
            trn.g_on = 1;
            trn.g_note = (uint8_t)trn_note(trn.idx);
            trn_on_note(TRN_GUIDE, trn.g_note);
            trn_sounding();
        }
        if (trn.g_note && trn.pos >= st + d - d / 8) {
            trn_guide_off();
            trn_sounding();
        }
        if (trn.pos < st + d)
            break;
        trn.g_on = 0;
        trn_next();
    }
    if (trn.idx >= s->len)
        trn_done();
}

/* BEAT: a note not played by the end of its window is missed */
static void trn_beat_step(void)
{
    const trn_song_t *s = trn_cur_song();
    while (trn.idx < s->len && trn.pos > (trn_q16(trn.start16)) + trn_window(trn.idx)) {
        trn.misses++;
        trn_feedback(FB_MISS);
        trn_next();
        trn_skip_rests();
    }
    if (trn.idx >= s->len)
        trn_done();
}

/* seq.c events_block (the audio ISR): every block of n samples */
static void trn_block(uint32_t n)
{
    if (trn.req_reset) {
        trn.req_reset = 0;
        trn_all_off();
    }
    if (trn.req_stop) {
        trn.req_stop = 0;
        trn_guide_off();
        tb_stop();
        trn.state = SS_STOP;
        trn.idx = 0;                                 /* (back to the top: the first key lights) */
        trn.start16 = 0;
        trn_sounding();
    }
    if (trn.req_start) {
        trn.req_start = 0;
        if (trn.game == TG_BAND)
            tb_start();
        else
            trn_song_start();
    }
    if (trn.game == TG_BAND) {
        tb_block(n);
        return;
    }
    if (trn.game == TG_EXPLORE) {
        trn_arp_block(n);
        return;
    }
    if ((trn.state != SS_COUNT && trn.state != SS_PLAY) || trn.mode == TM_WAIT)
        return;
    {   /* the clock: sixteenths Q16 at SPEED quarters a minute (FS * 15 samples a sixteenth at 1 BPM) */
        int32_t old = trn.pos, q;
        trn.acc += n * (uint32_t)trn.speed[TG_SONGS] * 65536u;
        q = (int32_t)(trn.acc / (FS * 15u));
        trn.acc -= (uint32_t)q * (FS * 15u);
        trn.pos = old + q;
        {   /* a click on each beat: the count-in (up to the first downbeat), and all along in BEAT; bar 1 accented */
            int32_t bq = trn_beat_q16(), base = trn_lead_q16() - 16 * trn_bar() * bq, bo, bn;
            bo = (old - base) / bq;
            bn = (trn.pos - base) / bq;
            if (bn != bo && (trn.pos < trn_lead_q16() || trn.mode == TM_BEAT))
                click_req = bn % trn_bar() ? 1u : 2u;
        }
    }
    if (trn.state == SS_COUNT) {
        if (trn.pos < 0)
            return;
        trn.state = SS_PLAY;
    }
    if (trn.mode == TM_WATCH)
        trn_watch_step();
    else
        trn_beat_step();
}

/* ------------------------------------------------------ the main loop --- */
static void trn_load_sound(void)
{
    const trn_inst_t *in = &TRN_INST[trn.sound[trn.game] % TRN_NINST];
    uint32_t i;
    if (trn.game == TG_BAND) {
        tb_load();
        return;
    }
    for (i = 0; i < 2u; i++) {
        track_t *t = &trk[i];
        if (trn.loaded[i] == (uint8_t)(in - TRN_INST + 1))
            continue;
        tb_loaded = 0;                               /* (BAND loads its sounds again) */
        set_engine_of(t, in->engine);
        apply_preset_to(t, in->preset);
        t->p[P_VOICE] = V_POLY;                      /* chords */
        t->p[P_AMODE] = 0;                           /* (Felucca's own arp off: ours plays) */
        trn.loaded[i] = (uint8_t)(in - TRN_INST + 1);
    }
}

static void trn_reset_sound(void)
{
    trn.req_reset = 1;
    panic_req |= 15u;                                /* every track: whatever still rings */
}

static void trn_set_game(uint32_t g)
{
    if (g == trn.game && !trn.force)
        return;
    trn.game = (uint8_t)g;
    trn_reset_sound();
    trn_load_sound();
    trn.force = 1;
}

static void trn_message(const char *s)
{
    trn.msg = s;
    trn.msg_ms = fm1_ms | 1u;
}

static int32_t trn_wrap(int32_t v, int32_t s, int32_t n) { v = (v + s) % n; return v < 0 ? v + n : v; }
static int32_t trn_clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

/* a turn's steps, a fast turn counts double (the speeds) */
static int32_t trn_fast(int32_t s) { return s > 1 || s < -1 ? 2 * s : s; }

static void trn_input(void)
{
    uint32_t pressed = fm1_input_edges(0), id, b;
    int32_t s[4], i;
    fm1_input_note_edges();                          /* (the keys are the ISR's: trn_keys) */
    panel_enc(EN_SELECT);                            /* the left knobs do nothing yet */
    panel_enc(EN_ALGO);
    panel_enc(EN_PRESET);
    for (id = 0; pressed; id++, pressed >>= 1) {
        if (!(pressed & 1u))
            continue;
        switch (b = panel_btn_of(id)) {
        case B_FX:
            trn_set_game(TG_EXPLORE);
            break;
        case B_SCL:
            trn_set_game(TG_SONGS);
            break;
        case B_ENV:
            trn_set_game(TG_BAND);
            break;
        case B_PLAY:
            if (trn.game == TG_BAND)
                tb_play_button();
            if (trn.game == TG_SONGS) {
                if (trn.state == SS_PLAY || trn.state == SS_COUNT)
                    trn.req_stop = 1;
                else
                    trn.req_start = 1;
            }
            break;
        case B_OCTDN:
        case B_OCTUP:
            if (trn.game == TG_EXPLORE) {
                uint32_t both = (1u << panel.btn[B_OCTDN]) | (1u << panel.btn[B_OCTUP]);
                trn.oct = (int8_t)((fm1_in.buttons & both) == both ? 0 : trn_clamp(trn.oct + (b == B_OCTUP ? 1 : -1), -2, 2));
                trn_reset_sound();
            }
            break;
        default:
            trn_message("MORE GAMES SOON");
            break;
        }
    }
    for (i = 0; i < 4; i++)
        s[i] = panel_enc(EN_K1 + (uint32_t)i);
    if (trn.game == TG_BAND) {
        tb_input(s);
        s[1] = 0;                                    /* (its KNOB 2 is PART, not SOUND: the song chose them) */
    } else if (trn.game == TG_EXPLORE) {
        if (s[0])
            trn.key = (uint8_t)trn_wrap(trn.key, s[0], 24);
        if (s[2]) {
            trn.shape = (uint8_t)trn_clamp(trn.shape + s[2], 0, TS_N - 1);
            trn_reset_sound();
        }
        if (s[3])
            trn.speed[TG_EXPLORE] = (uint16_t)trn_clamp(trn.speed[TG_EXPLORE] + trn_fast(s[3]), 40, 240);
    } else {
        if (s[0] || s[3]) {
            if (s[0]) {
                trn.song = (uint8_t)trn_wrap(trn.song, s[0], TRN_NSONG);
                trn.speed[TG_SONGS] = trn_cur_song()->bpm;
            }
            if (s[3])
                trn.mode = (uint8_t)trn_clamp(trn.mode + s[3], 0, TM_N - 1);
            trn_reset_sound();                       /* a new song or a new way: from the top, press PLAY */
        }
        if (s[2])
            trn.speed[TG_SONGS] = (uint16_t)trn_clamp(trn.speed[TG_SONGS] + trn_fast(s[2]), 30, 200);
    }
    if (s[1]) {
        trn.sound[trn.game] = (uint8_t)trn_wrap(trn.sound[trn.game], s[1], TRN_NINST);
        trn_reset_sound();
        trn_load_sound();
    }
    if ((trn.state == SS_DONE || tb_finale()) && !trn.cheered) {   /* the end of a song: a light runs over the keys */
        trn.cheered = 1;
        fm1_led_anim_start(0);
    } else if (trn.state != SS_DONE && !tb_finale()) {
        trn.cheered = 0;
    }
}

/* -------------------------------------------------------------- LEDs --- */
static void trn_put(uint8_t *a, uint32_t id)
{
    uint32_t p, r;
    for (p = 0; p < FM1_NCOL; p++)
        for (r = 1; r < 5u; r++)
            if (FM1_KEYMAP[r][p] == (int8_t)id)
                a[p] |= (uint8_t)(1u << r);
}

/* SONGS: the key to play now (lit) and the one after it (the mid level); WATCH: the one sounding */
static int32_t trn_target(int32_t *next)
{
    const trn_song_t *s = trn_cur_song();
    uint32_t i = trn.idx;
    *next = -1;
    if (trn.state == SS_DONE)
        return -1;
    if (trn.state == SS_STOP)
        i = 0;
    while (i < s->len && !trn_note(i))
        i++;
    if (i >= s->len)
        return -1;
    if (trn.mode == TM_WATCH && trn.state == SS_PLAY) {
        uint32_t j = i + 1u;
        while (j < s->len && !trn_note(j))
            j++;
        if (j < s->len)
            *next = trn_key_of(trn_keynote(trn_note(j)), 0);
        return trn.g_note ? trn_key_of(trn_keynote(trn.g_note), 0) : -1;
    }
    {
        uint32_t j = i + 1u;
        while (j < s->len && !trn_note(j))
            j++;
        if (j < s->len && trn.state != SS_STOP)
            *next = trn_key_of(trn_keynote(trn_note(j)), 0);
    }
    return trn_key_of(trn_keynote(trn_note(i)), 0);
}

static void trn_leds(void)
{
    uint8_t nl[FM1_NCOL] = {0}, nd[FM1_NCOL] = {0}, nm[FM1_NCOL] = {0}, nb[FM1_NCOL] = {0};
    uint32_t k, c;
    if (fm1_led_anim_on())                           /* the power-on sweep, a song's end: theirs */
        return;
    trn_put(trn.game == TG_EXPLORE ? nl : nd, panel.btn[B_FX]);
    trn_put(trn.game == TG_SONGS ? nl : nd, panel.btn[B_SCL]);
    trn_put(trn.game == TG_BAND ? nl : nd, panel.btn[B_ENV]);
    if (trn.game == TG_BAND) {
        tb_leds(nl, nd, nb);
    } else if (trn.game == TG_EXPLORE) {
        uint32_t pcs = trn_pcs(trn_root(), trn_minor()), snd = trn.sounding;
        for (k = 0; k < TRN_NKEY; k++) {
            uint32_t pc = (TRN_KEY0 + k) % 12u;
            if (pc == trn_root() || ((snd >> k) & 1u))
                trn_put(nl, 14u + k);                /* the root and what sounds: lit */
            else if ((pcs >> pc) & 1u)
                trn_put(nm, 14u + k);                /* the key's other notes: the mid level */
        }
        if (trn.oct)
            trn_put(nl, panel.btn[trn.oct < 0 ? B_OCTDN : B_OCTUP]);
    } else {
        int32_t next, t = trn_target(&next);
        int hint = trn.mode == TM_WAIT && trn.fb == FB_TRY && fm1_ms - trn.fb_ms < 1500u;
        if (t >= 0)
            trn_put(hint ? nb : nl, 14u + (uint32_t)t);   /* after a wrong key: the right one breathes */
        if (TRN_SHOW_NEXT && next >= 0 && next != t)
            trn_put(nd, 14u + (uint32_t)next);       /* the next one: the faint glow (the mid level was too much) */
        trn_put(trn.state == SS_PLAY || trn.state == SS_COUNT ? nl : nb, panel.btn[B_PLAY]);
        if (trn_cur_shift())                         /* a note past the keys: its OCT button lights */
            trn_put(nl, panel.btn[trn_cur_shift() > 0 ? B_OCTUP : B_OCTDN]);
    }
    for (c = 0; c < FM1_NCOL; c++) {
        fm1_led[c] = nl[c];
        fm1_led_dim[c] = nd[c];
        fm1_led_mid[c] = nm[c];
        fm1_led_breath[c] = nb[c];
    }
}

/* ------------------------------------------------------------ screen --- */
#define TRN_INK TRN_RGB(20, 20, 24)
static const uint16_t TRN_SQ[4] = {TRN_RGB(242, 96, 96), TRN_RGB(246, 200, 64), TRN_RGB(96, 204, 128), TRN_RGB(96, 152, 246)};
#define TRN_SQ_OFF TRN_RGB(110, 110, 116)
#define TRN_W_KEY TRN_RGB(232, 232, 232)
#define TRN_B_KEY TRN_RGB(36, 36, 40)
#define TRN_ROOT TRN_RGB(255, 150, 40)
#define TRN_IN_W TRN_RGB(255, 226, 140)
#define TRN_IN_B TRN_RGB(176, 132, 40)
#define TRN_GO TRN_RGB(80, 220, 120)
#define TRN_NEXT_W TRN_RGB(176, 236, 196)
#define TRN_NEXT_B TRN_RGB(52, 116, 76)
#define TRN_HELD TRN_RGB(96, 164, 255)

static char *trn_itoa(char *d, uint32_t v)
{
    char t[10];
    uint32_t n = 0;
    do
        t[n++] = (char)('0' + v % 10u);
    while ((v /= 10u) && n < sizeof t);
    while (n)
        *d++ = t[--n];
    *d = 0;
    return d;
}

static uint32_t trn_hash(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

/* the largest face s fits w in (the L face has only capitals, figures, # + - . /) */
static const aafont_t *trn_face(const char *s, int32_t w)
{
    if (large_face_has(s) && ink_w(&AF_L, s) <= w)
        return &AF_L;
    return ink_w(&AF_M, s) <= w ? &AF_M : &AF_S;
}

/* a knob's square: its name on top, the value big, a word under it */
static void trn_square(uint32_t i, const char *name, const char *val, const char *sub, int on)
{
    int32_t x = 4 + 59 * (int32_t)i, y = 4, w = 55, h = 64;
    uint16_t c = on ? TRN_SQ[i] : TRN_SQ_OFF;
    const aafont_t *f = trn_face(val, w - 6);
    int32_t vy = f == &AF_L ? 19 : f == &AF_M ? 26 : 28;
    cv_rrect(x, y, w, h, 8, c, T_BG);
    cv_text_in(x, y + 3, w, &AF_S, name, TRN_INK, c);
    cv_text_in(x, y + vy, w, f, val, TRN_INK, c);
    if (sub && sub[0])
        cv_text_in(x, y + 49, w, &AF_S, sub, TRN_INK, c);
}

/* the 27 keys, F3 .. G5, each its colour */
static void trn_keyboard(int32_t y, int32_t h, const uint16_t *col)
{
    uint32_t i;
    for (i = 0; i < 16u; i++)
        cv_rect(8 + 14 * (int32_t)i, y, 13, h, col[TRN_WHITE[i]]);
    for (i = 0; i < 11u; i++) {
        int32_t x = 8 + 14 * ((int32_t)TRN_BLACK_AFTER[i] + 1) - 5;
        cv_rect(x - 1, y, 11, h * 3 / 5 + 1, T_BG);
        cv_rect(x, y, 9, h * 3 / 5, col[TRN_BLACK[i]]);
    }
}

static int trn_black(uint32_t k) { uint32_t i; for (i = 0; i < 11u; i++) if (TRN_BLACK[i] == k) return 1; return 0; }

static const char *const TRN_FB[] = {"", "YES!", "TOO EARLY", "MISSED", "OOPS", "TRY AGAIN"};
static const uint16_t TRN_FB_C[] = {0, TRN_RGB(80, 220, 120), TRN_RGB(246, 200, 64), TRN_RGB(242, 96, 96),
                                    TRN_RGB(255, 150, 40), TRN_RGB(255, 150, 40)};

static uint32_t trn_stars(void)
{
    uint32_t t = trn.total ? trn.total : 1u;
    if (trn.mode == TM_BEAT)
        return trn.hits * 10u >= t * 9u ? 3u : trn.hits * 10u >= t * 6u ? 2u : 1u;
    return trn.misses <= 1u ? 3u : trn.misses * 4u <= t ? 2u : 1u;
}

static void trn_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    int32_t x, y;
    for (y = -r; y <= r; y++)
        for (x = -r; x <= r; x++)
            if (x * x + y * y <= r * r + r)
                cv_pset(cx + x, cy + y, c);
}

/* the top: the game, then the one big thing */
static void trn_draw_top(void)
{
    char b[24];
    int msg = trn.msg_ms && fm1_ms - trn.msg_ms < 1500u;
    uint16_t gc = trn.game == TG_EXPLORE ? TRN_SQ[0] : TRN_SQ[3];
    uint32_t st = trn.state;
    if (trn.game == TG_BAND) {
        tb_draw_top(msg);
        return;
    }
    int fbon = trn.fb && fm1_ms - trn.fb_ms < 800u;
    uint32_t h = trn_hash(trn_hash(trn_hash(trn.game, trn.key), (uint32_t)trn.oct), (uint32_t)msg);
    int32_t count = st == SS_COUNT ? (trn_lead_q16() - trn.pos + trn_beat_q16() - 1) / trn_beat_q16() : 0;
    int32_t next, tg = trn.game == TG_SONGS ? trn_target(&next) : -1;
    h = trn_hash(trn_hash(trn_hash(h, trn.song), st), (uint32_t)count);
    h = trn_hash(trn_hash(trn_hash(h, (uint32_t)tg), fbon ? trn.fb : 0u), trn.mode | (uint32_t)(trn_cur_shift() + 8) << 8);
    if (!trn.force && h == trn.sig[0])
        return;
    trn.sig[0] = h;
    cv_begin(240, 120, T_BG);
    cv_rrect(6, 4, 26, 22, 6, gc, T_BG);
    cv_text_in(6, 4 + CAP_IN(M, 22), 26, &AF_M, trn.game == TG_EXPLORE ? "1" : "2", TRN_INK, gc);
    cv_text(40, 4 + CAP_IN(M, 22), &AF_M, trn.game == TG_EXPLORE ? "EXPLORE" : "SONGS", T_TEXT);
    cv_rect(0, 31, 240, 1, T_LINE);
    if (trn.game == TG_EXPLORE) {
        if (trn.oct) {
            char *p = b;
            *p++ = 'O'; *p++ = 'C'; *p++ = 'T'; *p++ = ' '; *p++ = trn.oct > 0 ? '+' : '-';
            trn_itoa(p, (uint32_t)(trn.oct > 0 ? trn.oct : -trn.oct));
            cv_text_r(234, 4 + CAP_IN(S, 22), &AF_S, b, T_MID, T_BG);
        }
        cv_text_in(0, 40, 240, &AF_L, TRN_NN[trn_root()], T_TEXT, T_BG);
        cv_text_in(0, 78, 240, &AF_M, trn_minor() ? "MINOR" : "MAJOR", TRN_ROOT, T_BG);
        cv_text_in(0, 100, 240, &AF_S, msg ? trn.msg : "PLAY THE BRIGHT KEYS", T_MID, T_BG);
    } else {
        const trn_song_t *s = trn_cur_song();
        char *p = b;
        const char *t = TRN_NN[s->root];
        while (*t)
            *p++ = *t++;
        t = s->minor ? " MINOR" : " MAJOR";
        while ((*p++ = *t++))
            ;
        cv_text_r(234, 4 + CAP_IN(S, 22), &AF_S, b, T_MID, T_BG);
        cv_text_in(0, 38, 240, &AF_M, s->name, T_TEXT, T_BG);
        if (st == SS_STOP) {
            cv_text_in(0, 60, 240, &AF_L, "PLAY", TRN_GO, T_BG);
            cv_text_in(0, 100, 240, &AF_S, msg ? trn.msg : "PRESS THE PLAY BUTTON", T_MID, T_BG);
        } else if (st == SS_COUNT) {
            trn_itoa(b, (uint32_t)count);
            cv_text_in(0, 60, 240, &AF_L, b, TRN_SQ[1], T_BG);
            cv_text_in(0, 100, 240, &AF_S, "GET READY", T_MID, T_BG);
        } else if (st == SS_DONE) {
            uint32_t i, n = trn.mode == TM_WATCH ? 0u : trn_stars();
            cv_text_in(0, 58, 240, &AF_L, "YAY", TRN_SQ[1], T_BG);
            for (i = 0; i < 3u && n; i++)
                trn_disc(96 + 24 * (int32_t)i, 102, 9, i < n ? TRN_SQ[1] : T_DIM);
            if (!n)
                cv_text_in(0, 100, 240, &AF_S, "WELL DONE!", T_MID, T_BG);
        } else {
            if (tg >= 0)
                cv_text_in(0, 56, 240, &AF_L, TRN_NN[(TRN_KEY0 + (uint32_t)tg) % 12u], TRN_GO, T_BG);
            if (fbon)
                cv_text_in(0, 96, 240, &AF_M, TRN_FB[trn.fb % 6u], TRN_FB_C[trn.fb % 6u], T_BG);
            else if (trn_cur_shift())
                cv_text_in(0, 98, 240, &AF_S, trn_cur_shift() > 0 ? "HIGH NOTE: OCT+ IS ON" : "LOW NOTE: OCT- IS ON",
                           TRN_SQ[1], T_BG);
            else if (trn.mode == TM_WAIT)
                cv_text_in(0, 98, 240, &AF_S, "PLAY THE GREEN KEY", T_MID, T_BG);
        }
    }
    cv_blit(0, 0);
}

/* the middle: the keys as they light, a bar under them */
static void trn_draw_keys(void)
{
    uint16_t col[TRN_NKEY];
    uint32_t k, notes = fm1_in.notes, h, bar = 0, barc = 0;
    int32_t next = -1, tg = -1;
    if (trn.game == TG_BAND) {
        tb_draw_keys();
        return;
    }
    if (trn.game == TG_EXPLORE) {
        uint32_t pcs = trn_pcs(trn_root(), trn_minor()), snd = trn.sounding;
        for (k = 0; k < TRN_NKEY; k++) {
            uint32_t pc = (TRN_KEY0 + k) % 12u, blk = trn_black(k);
            col[k] = (snd >> k) & 1u ? TRN_GO : pc == trn_root() ? TRN_ROOT : (pcs >> pc) & 1u ? (blk ? TRN_IN_B : TRN_IN_W)
                     : blk ? TRN_B_KEY : TRN_W_KEY;
        }
        h = trn_hash(trn_hash(snd, trn.key), 1u);
    } else {
        const trn_song_t *s = trn_cur_song();
        tg = trn_target(&next);
        for (k = 0; k < TRN_NKEY; k++) {
            uint32_t blk = trn_black(k);
            col[k] = (int32_t)k == tg ? TRN_GO : TRN_SHOW_NEXT && (int32_t)k == next ? (blk ? TRN_NEXT_B : TRN_NEXT_W)
                     : (notes >> k) & 1u ? TRN_HELD : blk ? TRN_B_KEY : TRN_W_KEY;
        }
        if (trn.mode == TM_BEAT && trn.state == SS_PLAY && tg >= 0) {   /* how soon: full on the note's beat */
            int32_t d = (trn_q16(trn.start16)) - trn.pos, look = 4 << 16;
            d = d < 0 ? 0 : d > look ? look : d;
            bar = (uint32_t)(look - d) * 16u / (uint32_t)look;
            barc = 1;
        } else if (s->len) {                         /* how far into the song */
            bar = (uint32_t)trn.idx * 16u / s->len;
        }
        h = trn_hash(trn_hash(trn_hash((uint32_t)tg, (uint32_t)next), notes), bar * 2u + barc);
    }
    if (!trn.force && h == trn.sig[1])
        return;
    trn.sig[1] = h;
    cv_begin(240, 48, T_BG);
    trn_keyboard(2, 36, col);
    if (trn.game == TG_SONGS) {
        cv_rrect(8, 42, 224, 5, 2, T_RAISE, T_BG);
        if (bar)
            cv_rrect(8, 42, (int32_t)(224u * bar / 16u), 5, 2, barc ? TRN_GO : TRN_SQ[3], T_BG);
    }
    cv_blit(0, 120);
}

/* the bottom: the four knobs' squares (rule 1) */
static void trn_draw_squares(void)
{
    char sp[8], sg[8];
    uint32_t h = trn_hash(trn_hash(trn_hash(trn.game, trn.key), trn.shape), trn.mode);
    if (trn.game == TG_BAND) {
        tb_draw_squares();
        return;
    }
    h = trn_hash(trn_hash(trn_hash(h, trn.song), trn.sound[trn.game]), trn.speed[trn.game]);
    if (!trn.force && h == trn.sig[2])
        return;
    trn.sig[2] = h;
    trn_itoa(sp, trn.speed[trn.game]);
    cv_begin(240, 72, T_BG);
    if (trn.game == TG_EXPLORE) {
        static const char *const SHAPE[TS_N] = {"ONE", "CHORD", "ARP"};
        trn_square(0, "KEY", TRN_NN[trn_root()], trn_minor() ? "MINOR" : "MAJOR", 1);
        trn_square(1, "SOUND", TRN_INST[trn.sound[0] % TRN_NINST].name, "", 1);
        trn_square(2, "STYLE", SHAPE[trn.shape % TS_N], trn.shape == TS_ONE ? "NOTE" : "", 1);
        trn_square(3, "SPEED", sp, "BPM", trn.shape == TS_ARP);
    } else {
        static const char *const MODE[TM_N] = {"WATCH", "WAIT", "BEAT"};
        char *p = trn_itoa(sg, trn.song + 1u), of[8] = "OF ";
        (void)p;
        trn_itoa(of + 3, TRN_NSONG);
        trn_square(0, "SONG", sg, of, 1);
        trn_square(1, "SOUND", TRN_INST[trn.sound[1] % TRN_NINST].name, "", 1);
        trn_square(2, "SPEED", sp, "BPM", 1);
        trn_square(3, "MODE", MODE[trn.mode % TM_N], "", 1);
    }
    cv_blit(0, 168);
}

static void trn_draw(void)
{
    trn_draw_top();
    trn_draw_keys();
    trn_draw_squares();
    trn.force = 0;
}

#include "trainer_band.c"                        /* game 3 BAND */
static int tb_finale(void) { return trn.game == TG_BAND && tb.state == BS_FINALE; }

/* --------------------------------------------------------------- boot --- */
static void trn_init(void)
{
    memset(&trn, 0, sizeof trn);
    tb_init();
    trn.speed[TG_EXPLORE] = 120;
    trn.speed[TG_SONGS] = TRN_SONGS[0].bpm;
    trn.sound[TG_EXPLORE] = 0;                        /* PIANO */
    trn.sound[TG_SONGS] = 0;
    trn.mode = TM_WAIT;
    palette_set(7);                                  /* HI-CON: black, white text, real colours (GREY draws text grey) */
    trn_keys_hook = trn_keys;
    trn_block_hook = trn_block;
    trn.force = 1;
    trn_set_game(TG_EXPLORE);
    trn.force = 1;
    trn_on = 1;
}

/* main.c (and the browser build): one UI frame, and the input between frames */
static void app_frame(void)
{
    if (trn_on) {
        trn_input();
        trn_leds();
        trn_draw();
        return;
    }
    ui_input();
    settings_poll();                                 /* queued settings save: only while stopped */
    autosave_poll();                                 /* (1.2) the music, stopped and idle: project.c */
    ui_leds();
    ui_draw();
}
static void app_input(void)
{
    if (trn_on)
        trn_input();
    else
        ui_input();
}

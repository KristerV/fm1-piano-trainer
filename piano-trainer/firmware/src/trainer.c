/* SPDX-License-Identifier: GPL-3.0-only */
/* PIANO TRAINER: a learning app for kids on top of Felucca's sound engines. It owns the screen, the buttons, the
 * knobs, the keys and their LEDs; Felucca still makes the sound and runs the audio, the LEDs' scan and the rest.
 *
 * The knobs: the left four are the same in every game, the right four the game's own, and the screen shows both as
 * they sit on the panel (a 2 x 2 grid top left, four squares along the bottom).
 *   MASTER  volume              SELECT     the game (also FX, SCL, ENV)
 *   PRESETS the speed (BPM)     ALGORITHM  the sound (BAND: the chosen part's)
 *
 *   EXPLORE  KNOB 1 the root, 2 the scale (MAJOR, MINOR), 3 its notes (FULL: 7, PENTA: 5), 4 the style (ONE note, the
 *            CHORD, or ARP: the chord one note at a time). Its notes light up. OCT- / OCT+ move the sound.
 *   SONGS    KNOB 1 the song, 2 the part (ALL or four bars at a time), 3 the lights: the keys ahead (0, 1, 2:
 *            they strobe; the key to play is always lit). The buttons are the ways to play:
 *              SEQ   WAIT   (the default, at once) the next key lights and the song waits for it
 *              PLAY  WATCH  the song plays itself, its keys light as they sound
 *              REC   BEAT   as WAIT, and it records when you played each key (from the first one): at the end it
 *                           plays your playing back, your timing
 *   BAND     trainer_band.c, the same three ways.
 *
 * Where the work happens: the keys and the clocks in the audio ISR (seq.c calls trn_keys_hook from keyboard_block
 * and trn_block_hook from events_block while trn_on), so a key is judged on the block it sounds in; the knobs,
 * buttons, LEDs and the screen in the main loop (app_frame / app_input below, called by main.c and the browser
 * build in place of ui_input / ui_leds / ui_draw). */

#define TRN_RGB(r, g, b) ((uint16_t)((((r) & 0xF8u) << 8) | (((g) & 0xFCu) << 3) | ((uint32_t)(b) >> 3)))
#define TRN_KEY0 53u                 /* key 0 is F3 (MIDI 53), key 26 G5 */
#define TRN_NKEY 27u
#define TRN_VEL 100u
#define TRN_ME (&trk[0])             /* what the keys play */
#define TRN_GUIDE (&trk[1])          /* WATCH, the replay: the song playing itself (the same sound) */
#define TRN_REC 192u                 /* SONGS BEAT: the notes recorded */
#define TRN_AGAIN_MS 3000u           /* SONGS: after the end, WAIT again */

enum { TG_EXPLORE, TG_SONGS, TG_BAND, TG_N };
enum { TS_ONE, TS_CHORD, TS_ARP, TS_N };
enum { TM_WATCH, TM_WAIT, TM_BEAT, TM_N };
enum { SS_STOP, SS_COUNT, SS_PLAY, SS_DONE, SS_REPLAY };
enum { FB_NONE, FB_YES, FB_EARLY, FB_MISS, FB_OOPS, FB_TRY };
#define TH_N 3                       /* SONGS lights: the keys ahead shown (0..2), the one to play always lit */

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
    55,4, 64,4, 62,4, 60,4,  55,12, 55,2, 55,2,  55,4, 64,4, 62,4, 60,4,  57,16,     /* the verse */
    57,4, 65,4, 64,4, 62,4,  59,16,  67,4, 67,4, 65,4, 62,4,  64,16,
    55,4, 64,4, 62,4, 60,4,  55,16,  55,4, 64,4, 62,4, 60,4,  57,12, 57,4,
    57,4, 65,4, 64,4, 62,4,  67,4, 67,4, 67,4, 67,4,  69,4, 67,4, 65,4, 62,4,  60,8, 0,8,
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
#define KOROB_A \
    71,4, 66,2, 67,2, 69,4, 67,2, 66,2,  64,4, 64,2, 67,2, 71,4, 69,2, 67,2,  66,6, 67,2, 69,4, 71,4, \
    67,4, 64,4, 64,8, \
    69,6, 72,2, 76,4, 74,2, 72,2,  71,6, 67,2, 71,4, 69,2, 67,2,  66,4, 66,2, 67,2, 69,4, 71,4, \
    67,4, 64,4, 64,8,

static const uint8_t S_KOROB[] = {              /* Korobeiniki, Russian folk song (in E minor): the tune twice, the middle */
    KOROB_A KOROB_A
    71,8, 67,8,  69,8, 66,8,  67,8, 64,8,  63,16,  71,8, 67,8,  69,8, 66,8,  67,4, 71,4, 76,8,  75,16,
};
/* tpq: a length's units in a quarter, 4 (sixteenths) or 12 (sixteenths and triplets: TRN_SONGT). A note may lie past the
 * keys: it lights an octave in, OCT+ / OCT- lights, and its key plays the true note (trn_shift) */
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
    72,2, 0,4, 69,2, 0,1, 72,2, 0,1, 74,2, 0,7, 75,2, 0,7, 74,2, 0,7,
    72,2, 0,28, 79,2, 0,1, 78,2, 0,1, 77,2, 0,1, 75,2, 0,4, 76,2, 0,4,
    68,2, 0,1, 69,2, 0,1, 72,2, 0,4, 69,2, 0,1, 72,2, 0,1, 74,2, 0,7,
    79,2, 0,1, 78,2, 0,1, 77,2, 0,1, 75,2, 0,4, 76,2, 0,4, 84,2, 0,4,
    84,2, 0,1, 84,2, 0,16, 79,2, 0,1, 78,2, 0,1, 77,2, 0,1, 75,2, 0,4,
    76,2, 0,4, 68,2, 0,1, 69,2, 0,1, 72,2, 0,4, 69,2, 0,1, 72,2, 0,1,
    74,2, 0,7, 75,2, 0,7, 74,2, 0,7, 72,2, 0,22, 72,2, 0,1, 72,2, 0,4,
    72,2, 0,4, 72,2, 0,1, 74,2, 0,4, 76,2, 0,1, 72,2, 0,4, 69,2, 0,1,
    67,2, 0,10, 72,2, 0,1, 72,2, 0,4, 72,2, 0,4, 72,2, 0,1, 74,2, 0,1,
    76,2, 0,25, 72,2, 0,1, 72,2, 0,4, 72,2, 0,4, 72,2, 0,1, 74,2, 0,4,
    76,2, 0,1, 72,2, 0,4, 69,2, 0,1, 67,2, 0,10, 76,2, 0,1, 76,2, 0,4,
    76,2, 0,4, 72,2, 0,1, 76,2, 0,4, 79,2, 0,22, 72,2, 0,7, 67,2, 0,7,
    64,2, 0,7, 69,2, 0,4, 71,2, 0,4, 70,2, 0,1, 69,2, 0,4, 67,2, 0,2,
    76,2, 0,2, 79,2, 0,2, 81,2, 0,4, 77,2, 0,1, 79,2, 0,4, 76,2, 0,4,
    72,2, 0,1, 74,2, 0,1, 71,2, 0,7, 72,2, 0,7, 67,2, 0,7, 64,2, 0,7,
    69,2, 0,4, 71,2, 0,4, 70,2, 0,1, 69,2, 0,4, 67,2, 0,2, 76,2, 0,2,
    79,2, 0,2, 81,2, 0,4, 77,2, 0,1, 79,2, 0,4, 76,2, 0,4, 72,2, 0,1,
    74,2, 0,1, 71,2, 0,7, 76,2, 0,1, 72,2, 0,4, 67,2, 0,7, 68,2, 0,4,
    69,2, 0,1, 77,2, 0,4, 77,2, 0,1, 69,2, 0,10, 71,2, 0,2, 81,2, 0,2,
    81,2, 0,2, 81,2, 0,2, 79,2, 0,2, 77,2, 0,2, 76,2, 0,1, 72,2, 0,4,
    69,2, 0,1, 67,2, 0,10, 76,2, 0,1, 72,2, 0,4, 67,2, 0,7, 68,2, 0,4,
    69,2, 0,1, 77,2, 0,4, 77,2, 0,1, 69,2, 0,10, 71,2, 0,1, 77,2, 0,4,
    77,2, 0,1, 77,2, 0,2, 76,2, 0,2, 74,2, 0,2, 72,2, 0,22, 76,2, 0,1,
    72,2, 0,4, 67,2, 0,7, 68,2, 0,4, 69,2, 0,1, 77,2, 0,4, 77,2, 0,1,
    69,2, 0,10, 71,2, 0,2, 81,2, 0,2, 81,2, 0,2, 81,2, 0,2, 79,2, 0,2,
    77,2, 0,2, 76,2, 0,1, 72,2, 0,4, 69,2, 0,1, 67,2, 0,10, 76,2, 0,1,
    72,2, 0,4, 67,2, 0,7, 68,2, 0,4, 69,2, 0,1, 77,2, 0,4, 77,2, 0,1,
    69,2, 0,10, 71,2, 0,1, 77,2, 0,4, 77,2, 0,1, 77,2, 0,2, 76,2, 0,2,
    74,2, 0,2, 72,2, 0,22, 72,2, 0,1, 72,2, 0,4, 72,2, 0,4, 72,2, 0,1,
    74,2, 0,4, 76,2, 0,1, 72,2, 0,4, 69,2, 0,1, 67,2, 0,10, 72,2, 0,1,
    72,2, 0,4, 72,2, 0,4, 72,2, 0,1, 74,2, 0,1, 76,2, 0,25, 72,2, 0,1,
    72,2, 0,4, 72,2, 0,4, 72,2, 0,1, 74,2, 0,4, 76,2, 0,1, 72,2, 0,4,
    69,2, 0,1, 67,2, 0,10, 76,2, 0,1, 76,2, 0,4, 76,2, 0,4, 72,2, 0,1,
    76,2, 0,4, 79,2, 0,22, 76,2, 0,1, 72,2, 0,4, 67,2, 0,7, 68,2, 0,4,
    69,2, 0,1, 77,2, 0,4, 77,2, 0,1, 69,2, 0,10, 71,2, 0,2, 81,2, 0,2,
    81,2, 0,2, 81,2, 0,2, 79,2, 0,2, 77,2, 0,2, 76,2, 0,1, 72,2, 0,4,
    69,2, 0,1, 67,2, 0,10, 76,2, 0,1, 72,2, 0,4, 67,2, 0,7, 68,2, 0,4,
    69,2, 0,1, 77,2, 0,4, 77,2, 0,1, 69,2, 0,10, 71,2, 0,1, 77,2, 0,4,
    77,2, 0,1, 77,2, 0,2, 76,2, 0,2, 74,2, 0,2, 72,2,
};

static const uint8_t S_MOUNTAIN_KING[] = {             /* letters */
    62,2, 64,2, 65,2, 67,2, 69,2, 65,2, 69,4, 68,2, 64,2, 68,4, 67,2, 63,2,
    67,4, 62,2, 64,2, 65,2, 67,2, 69,2, 65,2, 69,2, 74,2, 72,2, 69,2, 65,2,
    69,2, 72,8, 62,2, 64,2, 65,2, 67,2, 69,2, 65,2, 69,4, 68,2, 64,2, 68,4,
    67,2, 63,2, 67,4, 62,2, 64,2, 65,2, 67,2, 69,2, 65,2, 69,2, 74,2, 72,2,
    69,2, 65,2, 69,2, 72,8, 69,2, 71,2, 72,2, 74,2, 76,2, 72,2, 76,4, 75,2,
    71,2, 75,4, 74,2, 70,2, 74,4, 69,2, 71,2, 72,2, 74,2, 76,2, 72,2, 76,2,
    81,2, 79,2, 76,2, 72,2, 76,2, 79,8,
};

static const uint8_t S_MARIO_3[] = {             /* smb3_ovr1.mid, track 1,4 */
    55,2, 0,6, 60,2, 0,2, 67,2, 0,6, 65,4, 0,8, 57,2, 0,2, 58,2, 0,6,
    59,10, 0,15, 79,3, 91,6, 0,26, 76,4, 0,8, 75,3, 0,1, 76,4, 0,16, 75,3,
    0,1, 76,4, 0,8, 69,4, 0,4, 72,4, 0,32, 76,4, 0,8, 75,3, 0,1, 76,4,
    0,4, 76,4, 0,4, 72,2, 0,6, 74,4, 0,52, 76,4, 0,8, 75,3, 0,1, 76,4,
    0,16, 75,3, 0,1, 76,4, 0,8, 69,4, 0,4, 72,4, 0,32, 76,4, 0,8, 75,3,
    0,1, 76,8, 67,8, 69,8, 72,8, 0,40, 69,4, 0,4, 69,2, 0,2, 72,4, 0,4,
    72,2, 0,10, 65,2, 0,2, 81,4, 0,8, 67,4, 0,4, 67,2, 0,2, 72,4, 0,4,
    72,2, 0,10, 64,2, 0,2, 79,4, 0,8, 65,4, 0,4, 65,2, 0,2, 69,4, 0,4,
    69,2, 0,10, 62,2, 0,2, 77,4, 0,8, 64,4, 0,4, 64,2, 0,2, 67,4, 0,4,
    67,2, 0,10, 60,2, 0,2, 76,4, 0,8, 69,4, 0,4, 69,2, 0,2, 72,4, 0,4,
    72,2, 0,10, 65,2, 0,2, 81,4, 0,8, 69,4, 0,4, 69,2, 0,2, 72,4, 0,4,
    72,2, 0,10, 66,2, 0,2, 81,4, 0,8, 71,4, 0,4, 71,2, 0,2, 72,4, 0,4,
    72,2, 0,2, 73,4, 0,4, 73,2, 0,2, 74,4, 0,4, 74,2, 0,10, 79,2, 0,14,
    79,4, 0,28, 76,4, 0,8, 75,3, 0,1, 76,4, 0,16, 75,3, 0,1, 76,4, 0,8,
    69,4, 0,4, 72,4, 0,32, 76,4, 0,8, 75,3, 0,1, 76,4, 0,4, 76,4, 0,8,
    72,2, 0,2, 74,4, 0,52, 76,4, 0,8, 75,3, 0,1, 76,4, 0,16, 75,3, 0,1,
    76,4, 0,8, 69,4, 0,4, 72,4, 0,32, 76,4, 0,8, 75,3, 0,1, 76,8, 67,8,
    69,8, 72,8, 0,40, 69,4, 0,4, 69,2, 0,2, 72,4, 0,4, 72,2, 0,10, 65,2,
    0,2, 81,4, 0,8, 67,4, 0,4, 67,2, 0,2, 72,4, 0,4, 72,2, 0,10, 64,2,
    0,2, 79,4, 0,8, 65,4, 0,4, 65,2, 0,2, 69,4, 0,4, 69,2, 0,10, 62,2,
    0,2, 77,4, 0,8, 64,4, 0,4, 64,2, 0,2, 67,4, 0,4, 67,2, 0,10, 60,2,
    0,2, 76,4, 0,8, 69,4, 0,4, 69,2, 0,2, 72,4, 0,4, 72,2, 0,10, 65,2,
    0,2, 81,4, 0,8, 69,4, 0,4, 69,2, 0,2, 72,4, 0,4, 72,2, 0,10, 66,2,
    0,2, 81,4, 0,8, 71,4, 0,4, 71,2, 0,2, 72,4, 0,4, 72,2, 0,2, 73,4,
    0,4, 73,2, 0,2, 74,4, 0,4, 74,2, 0,10, 79,2, 0,14, 79,4,
};


/* Grieg, Morning Mood (Peer Gynt): the flute's sunrise, in 6/8 (an eighth is 2), twice */
#define MORNING_PHRASE \
    67,2, 64,2, 62,2, 60,2, 62,2, 64,2,  67,2, 64,2, 62,2, 60,2, 62,2, 64,2, \
    62,2, 64,2, 67,2, 64,2, 67,2, 69,2,  64,2, 67,2, 64,2, 62,2, 60,4,
static const uint8_t S_MORNING[] = { MORNING_PHRASE MORNING_PHRASE };
/* Mozart, Eine kleine Nachtmusik: the opening, twice */
#define NACHT_PHRASE \
    67,4, 0,2, 62,2, 67,4, 0,2, 62,2,  67,2, 62,2, 67,2, 71,2, 74,8, \
    72,4, 0,2, 69,2, 72,4, 0,2, 69,2,  72,2, 69,2, 66,2, 69,2, 62,8,
static const uint8_t S_NACHT[] = { NACHT_PHRASE NACHT_PHRASE };
/* Joplin, The Entertainer: the main theme, in 2/4 (a bar is 8 sixteenths), from its pickup (D D#), twice */
#define ENTERTAINER_PHRASE \
    64,1, 72,2, 64,1, 72,2, 64,1, 72,1,  72,4, 72,1, 74,1, 75,1, 76,1, \
    72,1, 74,1, 76,2, 71,1, 74,2, 72,1,  72,6,
static const uint8_t S_ENTERTAINER[] = { 62,1, 63,1, ENTERTAINER_PHRASE 62,1, 63,1, ENTERTAINER_PHRASE };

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
    TRN_SONG("MOUNTAIN KING", 2, 1, 110, S_MOUNTAIN_KING),
    TRN_SONGT("MARIO 3", 0, 0, 100, 12, S_MARIO_3),
    TRN_SONGM("MORNING MOOD", 0, 0, 90, 4, 6, 2, 0, S_MORNING),     /* 6/8: two dotted quarters a bar */
    TRN_SONG("NACHTMUSIK", 7, 0, 120, S_NACHT),
    TRN_SONGM("ENTERTAINER", 0, 0, 80, 4, 4, 2, 2, S_ENTERTAINER),  /* 2/4, a pickup of two sixteenths */
};
#define TRN_NSONG (sizeof TRN_SONGS / sizeof TRN_SONGS[0])

/* ------------------------------------------------------------- state --- */
static const char *const TRN_NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const TRN_GAME[TG_N] = {"EXPLORE", "SONGS", "BAND"};
static const char *const TRN_MODE[TM_N] = {"WATCH", "WAIT", "REC"};
static const uint8_t TRN_WHITE[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};

/* EXPLORE's scales: major and natural minor (7 notes), and their pentatonics (5: without the 4th and 7th, or the 2nd
 * and 6th: the notes that never clash) */
static const uint8_t TRN_SCALE[2][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}};
static const uint8_t TRN_PENTA[2][5] = {{0, 2, 4, 7, 9}, {0, 3, 5, 7, 10}};

static struct {
    /* the main loop's (the ISR reads them) */
    uint8_t game, root, minor, penta, shape, song, part, hint, mode;   /* EXPLORE: root, minor, penta; SONGS: the rest */
    uint8_t sound[TG_N];
    int8_t oct;                                       /* EXPLORE: -2 .. +2 */
    uint16_t speed[TG_N];                             /* EXPLORE: the ARP's eighths; SONGS, BAND: quarters */
    uint8_t force, cheered, loaded[2];
    uint32_t msg_ms, sig[3], done_ms;
    const char *msg;
    /* requests, main -> ISR (set by the main loop, cleared by the ISR) */
    volatile uint8_t req_reset, req_start, req_stop;  /* req_start: the way (TM_*) + 1 */
    /* the ISR's (the main loop reads them) */
    volatile uint8_t state, fb;
    volatile uint16_t idx, end, hits, misses, total;
    volatile uint32_t sounding, fb_ms;
    volatile int32_t pos;                             /* the song's place: sixteenths Q16 (< its first note: the count-in) */
    uint32_t acc;                                     /* the clock's remainder */
    uint16_t start16, bound16;                        /* where note idx starts; the part's first downbeat (song units) */
    uint8_t g_on, g_note;                             /* WATCH: note idx started, the guide's sounding note */
    uint8_t clk;                                      /* REC: the clock runs (from the first right key) */
    uint8_t kc[TRN_NKEY], kn[TRN_NKEY][4];            /* per key: the notes it started */
    uint8_t ktrk[TRN_NKEY];                           /* .. and on which track (BAND: the part's; else track 1) */
    uint8_t held[8], nheld;                           /* ARP: the keys down, the last on top */
    uint8_t arp_i, arp_note;
    uint32_t arp_acc;
    /* SONGS BEAT: what was played (time Q16, length Q8 sixteenths, note, key), then its replay */
    uint16_t rec_n, rp_i;
    int32_t rec_t[TRN_REC];
    uint16_t rec_len[TRN_REC];
    uint8_t rec_note[TRN_REC], rec_key[TRN_REC];
    uint8_t off_note[8], noff;
    int32_t off_end[8];
} trn;
static uint8_t tb_loaded;                             /* BAND: its sounds are on the tracks (0: load them) */

/* what the screen shows, built every frame (trn_view, tb_view); each strip redraws when its part changes. What
 * belongs together sits together: the left knobs' 2 x 2; the way, the key to play and how it went (top right); the
 * song and its part in the colours of their squares, just above them; the squares */
typedef struct {
    char mv[4][12];                                   /* (top) the left knobs: VOLUME GAME / SPEED SOUND */
    const char *title;                                /* .. the way (WAIT, WATCH, BEAT) or the game, */
    uint16_t tcol;
    char big[24];                                     /* .. what key we're on, */
    uint16_t bigc;
    char fb[24];                                      /* .. how it went (YES!, TRY AGAIN, GET READY), */
    uint16_t fbc;
    char sub[24];                                     /* .. a word (OCT+), */
    uint16_t subc;
    uint8_t stars;                                    /* .. the stars at the end */
    const char *chip[4];                              /* (middle) BAND's parts, */
    uint16_t chipc[4];
    uint8_t nchip;
    char name[28];                                    /* .. KNOB 1's words (the song), */
    uint16_t namec;
    char name2[20];                                   /* .. KNOB 2's (the part), */
    uint16_t name2c;
    uint8_t bar;                                      /* .. how far (0..16) */
    uint16_t barc;
    const char *sqn[4];                               /* (bottom) KNOB 1..4's squares */
    char sqv[4][12], sqs[4][12];
    uint8_t sqon[4];
} trn_view_t;

/* game 3 BAND, trainer_band.c (included at the end) */
static void tb_down(uint32_t k);
static void tb_up(uint32_t k);
static void tb_block(uint32_t n);
static void tb_start(uint32_t mode);
static void tb_stop(void);
static void tb_load(void);
static void tb_input(const int32_t *s);
static void tb_sound_turn(int32_t s);
static const char *tb_sound_name(void);
static void tb_mode_button(uint32_t mode);
static void tb_leds(uint8_t *nl, uint8_t *nd, uint8_t *nm, uint8_t *nb);
static void tb_view(trn_view_t *v);
static void tb_init(void);
static int tb_finale(void);
static void tb_auto(void);

static const trn_song_t *trn_cur_song(void) { return &TRN_SONGS[trn.song % TRN_NSONG]; }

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

/* song notes: their lengths, the clock, the metronome */
static uint32_t trn_dur(uint32_t i) { return trn_cur_song()->n[2u * i + 1u]; }
static uint32_t trn_note(uint32_t i) { return trn_cur_song()->n[2u * i]; }
static uint32_t trn_tpq(void) { return trn_cur_song()->tpq ? trn_cur_song()->tpq : 4u; }
static int32_t trn_q16(uint32_t u) { return (int32_t)(u * 262144u / trn_tpq()); }       /* units -> sixteenths Q16 */
static uint32_t trn_beat_u(void) { return trn_cur_song()->beat ? trn_cur_song()->beat : trn_tpq(); }
static int32_t trn_beat_q16(void) { return trn_q16(trn_beat_u()); }
static int32_t trn_bar(void) { return trn_cur_song()->bar ? trn_cur_song()->bar : 4; }
static uint32_t trn_part_u(void) { return 4u * (uint32_t)trn_bar() * trn_beat_u(); }   /* a part: four bars */
/* the part (0..) a note starting at u is in: four bars from the first downbeat (a pickup: the first part) */
static uint32_t trn_part_of(uint32_t u)
{
    uint32_t lead = trn_cur_song()->lead;
    return u < lead ? 0u : (u - lead) / trn_part_u();
}
static uint32_t trn_nparts(void)
{
    const trn_song_t *s = trn_cur_song();
    uint32_t i, u = 0, last = 0;
    for (i = 0; i < s->len; i++) {
        if (s->n[2u * i])
            last = u;
        u += s->n[2u * i + 1u];
    }
    return trn_part_of(last) + 1u;
}
/* the notes [*a, *b) of part p (0: ALL, 1..), where *a starts and the part's first downbeat (units) */
static void trn_range(uint32_t p, uint16_t *a, uint16_t *b, uint16_t *ua, uint16_t *bound)
{
    const trn_song_t *s = trn_cur_song();
    uint32_t i, u = 0, lead = s->lead;
    *a = 0;
    *b = s->len;
    *ua = 0;
    *bound = (uint16_t)lead;
    if (!p)
        return;
    for (i = 0; i < s->len && trn_part_of(u) < p - 1u; i++)
        u += s->n[2u * i + 1u];
    *a = (uint16_t)i;
    *ua = (uint16_t)u;
    *bound = (uint16_t)(lead + (p - 1u) * trn_part_u());
    for (; i < s->len && trn_part_of(u) < p; i++)
        u += s->n[2u * i + 1u];
    *b = (uint16_t)i;
}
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
/* the first note to play from idx on (the end: none) */
static uint32_t trn_ahead(uint32_t i)
{
    while (i < trn.end && !trn_note(i))
        i++;
    return i;
}
/* the shift of the note to play now: the keys play that octave, OCT shows it */
static int32_t trn_cur_shift(void)
{
    uint32_t i;
    if (trn.game != TG_SONGS || trn.state == SS_DONE || trn.state == SS_REPLAY)
        return 0;
    i = trn_ahead(trn.idx);
    return i < trn.end ? trn_shift(trn_note(i)) : 0;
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
            if ((b = trn_key_of(trn.game == TG_SONGS ? trn_keynote(trn.kn[k][i]) : trn.kn[k][i], oct)) >= 0)
                m |= 1u << b;
    if (trn.arp_note && (b = trn_key_of(trn.arp_note, oct)) >= 0)
        m |= 1u << b;
    if (trn.g_note && (b = trn_key_of(trn_keynote(trn.g_note), 0)) >= 0)
        m |= 1u << b;
    for (k = 0; k < trn.noff; k++)                   /* (the replay's) */
        if ((b = trn_key_of(trn_keynote(trn.off_note[k]), 0)) >= 0)
            m |= 1u << b;
    trn.sounding = m;
}

/* EXPLORE: the scale's notes as pitch classes (bit 0 = C) */
static uint32_t trn_scale_pcs(void)
{
    uint32_t m = 0, i, mi = trn.minor & 1u;
    if (trn.penta)
        for (i = 0; i < 5u; i++)
            m |= 1u << ((trn.root + TRN_PENTA[mi][i]) % 12u);
    else
        for (i = 0; i < 7u; i++)
            m |= 1u << ((trn.root + TRN_SCALE[mi][i]) % 12u);
    return m;
}

/* EXPLORE CHORD, ARP: a note's chord in the key, the key's own triad on it (C in C major: C E G, D: D F A); a note
 * outside the key: its major triad */
static uint32_t trn_chord(uint32_t note, uint8_t *out)
{
    const uint8_t *sc = TRN_SCALE[trn.minor & 1u];
    uint32_t pc = (note + 12u - trn.root) % 12u, d, j;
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
    uint32_t k;
    if (trn.g_note)
        trn_off_note(TRN_GUIDE, trn.g_note);
    trn.g_note = 0;
    for (k = 0; k < trn.noff; k++)
        trn_off_note(TRN_GUIDE, trn.off_note[k]);
    trn.noff = 0;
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
    trn.fb = FB_NONE;
    trn_sounding();
}

static void trn_next(void)
{
    trn.start16 = (uint16_t)(trn.start16 + trn_dur(trn.idx));
    trn.idx++;
}
static void trn_skip_rests(void)
{
    while (trn.idx < trn.end && !trn_note(trn.idx))
        trn_next();
}

static void trn_feedback(uint32_t fb)
{
    trn.fb = (uint8_t)fb;
    trn.fb_ms = fm1_ms;
}

/* SONGS: from the part's top, the way `mode` */
static void trn_song_start(uint32_t mode)
{
    uint16_t a, b, ua, bound;
    uint32_t i, n = 0;
    trn_guide_off();
    trn.mode = (uint8_t)mode;
    trn_range(trn.part, &a, &b, &ua, &bound);
    for (i = a; i < b; i++)
        n += trn_note(i) != 0u;
    trn.total = (uint16_t)n;
    trn.hits = trn.misses = 0;
    trn.idx = a;
    trn.end = b;
    trn.start16 = ua;
    trn.bound16 = bound;
    trn.g_on = 0;
    trn.acc = 0;
    trn.rec_n = 0;
    trn.fb = FB_NONE;
    if (mode != TM_WATCH)
        trn_skip_rests();
    if (mode != TM_WATCH) {                          /* WAIT, REC: the song waits for every key (REC's clock: from
                                                      * the first right one) */
        trn.pos = 0;
        trn.clk = 0;
        trn.state = SS_PLAY;
    } else {                                         /* a bar's count-in, ending on the part's first downbeat */
        trn.pos = trn_q16(bound) - trn_bar() * trn_beat_q16();
        trn.state = SS_COUNT;
        click_req = 2;
    }
    trn_sounding();
}

/* BEAT's end: what was played, played back (your timing) */
static void trn_replay_start(void)
{
    trn_guide_off();
    trn.rp_i = 0;
    trn.pos = trn.rec_t[0] - trn_beat_q16() / 2;
    trn.acc = 0;
    trn.state = SS_REPLAY;
}

static void trn_done(void)
{
    trn_guide_off();
    if (trn.mode == TM_BEAT && trn.rec_n) {
        trn_replay_start();
        return;
    }
    trn.state = SS_DONE;
    trn_sounding();
}

/* how far from its moment a BEAT key still counts: ~150 ms, at most half the note (Q16 sixteenths) */
static int32_t trn_window(uint32_t i)
{
    int32_t w = (int32_t)trn.speed[TG_SONGS] * 655, h = trn_q16(trn_dur(i)) / 2;
    return w < h ? w : h;
}

/* a key down in SONGS (WAIT, REC): does it play the song's note? 1: yes, the next one is up */
static uint32_t trn_judge(uint32_t note)
{
    if (trn.idx >= trn.end || trn.mode == TM_WATCH || trn.state != SS_PLAY)
        return 0;
    if (note != trn_keynote(trn_note(trn.idx))) {
        trn.misses++;
        trn_feedback(FB_TRY);
        return 0;
    }
    trn.hits++;
    trn_feedback(FB_YES);
    trn_next();
    trn_skip_rests();
    return 1;
}

/* SONGS BEAT: a key down or up while the clock runs, into the recording */
static void trn_rec_down(uint32_t k, uint32_t note)
{
    if (trn.rec_n >= TRN_REC)
        return;
    if (!trn.clk) {                                  /* the first right key: the clock starts */
        trn.clk = 1;
        trn.pos = 0;
        trn.acc = 0;
    }
    trn.rec_t[trn.rec_n] = trn.pos;
    trn.rec_note[trn.rec_n] = (uint8_t)note;
    trn.rec_key[trn.rec_n] = (uint8_t)k;
    trn.rec_len[trn.rec_n] = 0;
    trn.rec_n++;
}
static void trn_rec_up(uint32_t k)
{
    uint32_t i = trn.rec_n;
    if (trn.state != SS_PLAY || trn.mode != TM_BEAT)
        return;
    while (i--)
        if (trn.rec_key[i] == k && !trn.rec_len[i]) {
            int32_t d = (trn.pos - trn.rec_t[i]) >> 8;
            trn.rec_len[i] = (uint16_t)(d < 32 ? 32 : d > 65535 ? 65535 : d);
            return;
        }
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
        if (trn_judge(note) && trn.mode == TM_BEAT)
            trn_rec_down(k, snd);                    /* REC: the right key, when it was played */
        if (trn.state == SS_PLAY && trn.mode != TM_WATCH && trn.idx >= trn.end)
            trn_done();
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
    if (trn.game == TG_SONGS)
        trn_rec_up(k);
    if (trn.game == TG_BAND)
        tb_up(k);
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
    uint32_t step = FS * 30u / (trn.speed[TG_EXPLORE] ? trn.speed[TG_EXPLORE] : 120u), cn;
    uint8_t ch[4];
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
    cn = trn_chord((uint32_t)((int32_t)(TRN_KEY0 + trn.held[trn.nheld - 1u]) + 12 * trn.oct), ch);
    trn_arp_stop();
    trn.arp_note = ch[trn.arp_i % cn];
    trn.arp_i = (uint8_t)((trn.arp_i + 1u) % cn);
    trn_on_note(TRN_ME, trn.arp_note);
    trn_sounding();
}

/* WATCH: the guide plays note idx from its start to 7/8 of it */
static void trn_watch_step(void)
{
    while (trn.idx < trn.end) {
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
            trn_off_note(TRN_GUIDE, trn.g_note);
            trn.g_note = 0;
            trn_sounding();
        }
        if (trn.pos < st + d)
            break;
        trn.g_on = 0;
        trn_next();
    }
    if (trn.idx >= trn.end)
        trn_done();
}

/* BEAT: a note not played by the end of its window is missed; the end: after the last note's time */
static void trn_beat_step(void)
{
    while (trn.idx < trn.end && trn.pos > trn_q16(trn.start16) + trn_window(trn.idx)) {
        trn.misses++;
        trn_feedback(FB_MISS);
        trn_next();
        trn_skip_rests();
    }
    if (trn.idx >= trn.end && trn.pos >= trn_q16(trn.start16))
        trn_done();
}

/* the replay: each recorded note at its time, for its length */
static void trn_replay_step(void)
{
    uint32_t k;
    for (k = 0; k < trn.noff;) {
        if (trn.off_end[k] <= trn.pos) {
            trn_off_note(TRN_GUIDE, trn.off_note[k]);
            trn.noff--;
            trn.off_note[k] = trn.off_note[trn.noff];
            trn.off_end[k] = trn.off_end[trn.noff];
            trn_sounding();
        } else {
            k++;
        }
    }
    while (trn.rp_i < trn.rec_n && trn.rec_t[trn.rp_i] <= trn.pos) {
        uint32_t i = trn.rp_i++;
        if (trn.noff == sizeof trn.off_note) {       /* (eight sound already: the oldest ends) */
            trn_off_note(TRN_GUIDE, trn.off_note[0]);
            trn.noff--;
            trn.off_note[0] = trn.off_note[trn.noff];
            trn.off_end[0] = trn.off_end[trn.noff];
        }
        trn_on_note(TRN_GUIDE, trn.rec_note[i]);
        trn.off_note[trn.noff] = trn.rec_note[i];
        trn.off_end[trn.noff] = trn.rec_t[i] + ((int32_t)(trn.rec_len[i] ? trn.rec_len[i] : 0x400u) << 8);   /* (still held: a quarter) */
        trn.noff++;
        trn_sounding();
    }
    if (trn.rp_i >= trn.rec_n && !trn.noff) {
        trn.state = SS_DONE;
        trn_sounding();
    }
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
        trn_sounding();
    }
    if (trn.req_start) {
        uint32_t m = trn.req_start - 1u;
        trn.req_start = 0;
        if (trn.game == TG_BAND)
            tb_start(m);
        else if (trn.game == TG_SONGS)
            trn_song_start(m);
    }
    if (trn.game == TG_BAND) {
        tb_block(n);
        return;
    }
    if (trn.game == TG_EXPLORE) {
        trn_arp_block(n);
        return;
    }
    if (!(((trn.state == SS_COUNT || trn.state == SS_PLAY) && (trn.mode == TM_WATCH || (trn.mode == TM_BEAT && trn.clk))) ||
          trn.state == SS_REPLAY))
        return;
    {   /* the clock: sixteenths Q16 at SPEED quarters a minute (FS * 15 samples a sixteenth at 1 BPM) */
        int32_t old = trn.pos, q;
        trn.acc += n * (uint32_t)trn.speed[TG_SONGS] * 65536u;
        q = (int32_t)(trn.acc / (FS * 15u));
        trn.acc -= (uint32_t)q * (FS * 15u);
        trn.pos = old + q;
        if (trn.state != SS_REPLAY && trn.mode == TM_WATCH) {   /* WATCH's count-in: a click a beat to the downbeat */
            int32_t bq = trn_beat_q16(), base = trn_q16(trn_cur_song()->lead) - 16 * trn_bar() * bq, bo, bn;
            bo = (old - base) / bq;
            bn = (trn.pos - base) / bq;
            if (bn != bo && trn.pos < trn_q16(trn.bound16))
                click_req = bn % trn_bar() ? 1u : 2u;
        }
    }
    if (trn.state == SS_REPLAY) {
        trn_replay_step();
        return;
    }
    if (trn.state == SS_COUNT) {
        if (trn.pos < trn_q16(trn.start16))
            return;
        trn.state = SS_PLAY;
    }
    if (trn.mode == TM_WATCH)
        trn_watch_step();                            /* (REC: only the clock, for the recording) */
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

/* SONGS: from the part's top, the way `mode` (WAIT: at once, the default) */
static void trn_restart(uint32_t mode)
{
    trn_reset_sound();
    trn.req_start = (uint8_t)(mode + 1u);
    trn.done_ms = 0;
}

static void trn_set_game(uint32_t g)
{
    if (g == trn.game && !trn.force)
        return;
    trn.game = (uint8_t)g;
    trn_reset_sound();
    trn_load_sound();
    if (g == TG_SONGS)
        trn_restart(TM_WAIT);
    if (g == TG_BAND)
        tb_auto();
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

/* SONGS: PLAY WATCH, REC BEAT, SEQ WAIT; the way that is playing again: back to WAIT */
static void trn_mode_button(uint32_t mode)
{
    uint32_t live = trn.state == SS_COUNT || trn.state == SS_PLAY || trn.state == SS_REPLAY;
    trn_restart(live && trn.mode == mode && mode != TM_WAIT ? TM_WAIT : mode);
}

static void trn_input(void)
{
    uint32_t pressed = fm1_input_edges(0), id, b;
    int32_t s[4], i, sel, alg, pre;
    fm1_input_note_edges();                          /* (the keys are the ISR's: trn_keys) */
    for (id = 0; pressed; id++, pressed >>= 1) {
        if (!(pressed & 1u))
            continue;
        switch (b = panel_btn_of(id)) {
        case B_PLAY:
        case B_REC:
        case B_SEQ: {
            uint32_t m = b == B_PLAY ? TM_WATCH : b == B_REC ? TM_BEAT : TM_WAIT;
            if (trn.game == TG_SONGS)
                trn_mode_button(m);
            else if (trn.game == TG_BAND)
                tb_mode_button(m);
            break;
        }
        case B_OCTDN:
        case B_OCTUP:
            if (trn.game == TG_EXPLORE) {
                uint32_t both = (1u << panel.btn[B_OCTDN]) | (1u << panel.btn[B_OCTUP]);
                trn.oct = (int8_t)((fm1_in.buttons & both) == both ? 0 : trn_clamp(trn.oct + (b == B_OCTUP ? 1 : -1), -2, 2));
                trn_reset_sound();
            }
            break;
        default:                                     /* (the rest: nothing yet; the game is SELECT's) */
            break;
        }
    }
    /* the left knobs: the game, the sound, the speed */
    sel = panel_enc(EN_SELECT);
    alg = panel_enc(EN_ALGO);
    pre = panel_enc(EN_PRESET);
    if (sel)
        trn_set_game((uint32_t)trn_wrap(trn.game, sel > 0 ? 1 : -1, TG_N));
    if (pre)
        trn.speed[trn.game] = (uint16_t)trn_clamp(trn.speed[trn.game] + trn_fast(pre), trn.game == TG_EXPLORE ? 40 : 30,
                                                  trn.game == TG_EXPLORE ? 240 : 200);
    for (i = 0; i < 4; i++)
        s[i] = panel_enc(EN_K1 + (uint32_t)i);
    if (trn.game == TG_BAND) {
        if (alg)
            tb_sound_turn(alg);
        tb_input(s);
    } else {
        if (trn.game == TG_EXPLORE) {
            if (s[0])
                trn.root = (uint8_t)trn_wrap(trn.root, s[0], 12);
            if (s[1])
                trn.minor = (uint8_t)trn_clamp(trn.minor + s[1], 0, 1);
            if (s[2])
                trn.penta = (uint8_t)trn_clamp(trn.penta + s[2], 0, 1);
            if (s[3]) {
                trn.shape = (uint8_t)trn_clamp(trn.shape + s[3], 0, TS_N - 1);
                trn_reset_sound();
            }
        } else {
            if (s[0] || s[1]) {
                if (s[0]) {
                    trn.song = (uint8_t)trn_wrap(trn.song, s[0], TRN_NSONG);
                    trn.speed[TG_SONGS] = trn_cur_song()->bpm;
                    trn.part = 0;
                }
                if (s[1])
                    trn.part = (uint8_t)trn_clamp(trn.part + s[1], 0, (int32_t)trn_nparts());
                trn_restart(TM_WAIT);                /* a new song or part: from its top, WAIT */
            }
            if (s[2])
                trn.hint = (uint8_t)trn_clamp(trn.hint + s[2], 0, TH_N - 1);
        }
        if (alg) {
            trn.sound[trn.game] = (uint8_t)trn_wrap(trn.sound[trn.game], alg, TRN_NINST);
            trn_reset_sound();
            trn_load_sound();
            if (trn.game == TG_SONGS)
                trn.req_start = TM_WAIT + 1u;
        }
    }
    if (trn.game == TG_SONGS && trn.state == SS_DONE) {   /* the end: a moment, then WAIT from the top again */
        if (!trn.done_ms)
            trn.done_ms = fm1_ms | 1u;
        else if (fm1_ms - trn.done_ms > TRN_AGAIN_MS)
            trn_restart(TM_WAIT);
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

/* SONGS: the key to play now (WATCH: the one sounding), and the n keys after it in ahead[] (-1: none) */
static int32_t trn_target(int32_t *ahead, uint32_t n)
{
    uint32_t i, j, a;
    for (a = 0; a < n; a++)
        ahead[a] = -1;
    if (trn.state == SS_DONE || trn.state == SS_REPLAY || trn.state == SS_STOP)
        return -1;
    i = trn_ahead(trn.idx);
    if (i >= trn.end)
        return -1;
    for (a = 0, j = i; a < n; a++) {
        j = trn_ahead(j + 1u);
        if (j >= trn.end)
            break;
        ahead[a] = trn_key_of(trn_keynote(trn_note(j)), 0);
    }
    if (trn.mode == TM_WATCH && trn.state == SS_PLAY)
        return trn.g_note ? trn_key_of(trn_keynote(trn.g_note), 0) : -1;
    return trn_key_of(trn_keynote(trn_note(i)), 0);
}

/* the keys ahead: dim, and a fast even flicker (on and off alike, ~8 a second), all in step */
#define TRN_STROBE_MS 120u
static int trn_strobe(void) { return fm1_ms % TRN_STROBE_MS < TRN_STROBE_MS / 2u; }

static void trn_leds(void)
{
    uint8_t nl[FM1_NCOL] = {0}, nd[FM1_NCOL] = {0}, nm[FM1_NCOL] = {0}, nb[FM1_NCOL] = {0};
    uint32_t k, c;
    if (fm1_led_anim_on())                           /* the power-on sweep, a song's end: theirs */
        return;
    if (trn.game == TG_BAND) {
        tb_leds(nl, nd, nm, nb);
    } else if (trn.game == TG_EXPLORE) {
        uint32_t pcs = trn_scale_pcs(), snd = trn.sounding;
        for (k = 0; k < TRN_NKEY; k++) {
            uint32_t pc = (TRN_KEY0 + k) % 12u;
            if (pc == trn.root || ((snd >> k) & 1u))
                trn_put(nl, 14u + k);                /* the root and what sounds: lit */
            else if ((pcs >> pc) & 1u)
                trn_put(nm, 14u + k);                /* the scale's other notes: the mid level */
        }
        if (trn.oct)
            trn_put(nl, panel.btn[trn.oct < 0 ? B_OCTDN : B_OCTUP]);
    } else {
        int32_t ah[2], t = trn_target(ah, 2);
        uint32_t live = trn.state == SS_COUNT || trn.state == SS_PLAY, a;
        int hint = trn.mode != TM_WATCH && trn.fb == FB_TRY && fm1_ms - trn.fb_ms < 1500u;
        if (trn.state == SS_REPLAY) {                /* the replay: its keys as they sound */
            for (k = 0; k < TRN_NKEY; k++)
                if ((trn.sounding >> k) & 1u)
                    trn_put(nl, 14u + k);
        } else {
            if (t >= 0)
                trn_put(hint ? nb : nl, 14u + (uint32_t)t);   /* after a wrong key: the right one breathes */
            for (a = 0; a < trn.hint && a < 2u; a++)  /* the keys ahead flicker: the next at the mid level, then the glow */
                if (ah[a] >= 0 && ah[a] != t && trn_strobe())
                    trn_put(a ? nd : nm, 14u + (uint32_t)ah[a]);
        }
        trn_put(live && trn.mode == TM_WATCH ? nl : nd, panel.btn[B_PLAY]);
        trn_put((live && trn.mode == TM_BEAT) || trn.state == SS_REPLAY ? nl : nd, panel.btn[B_REC]);
        trn_put(trn.mode == TM_WAIT && trn.state == SS_PLAY ? nl : nd, panel.btn[B_SEQ]);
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
#define TRN_SQ_OFF TRN_RGB(72, 72, 78)
#define TRN_MINI TRN_RGB(56, 60, 72)
#define TRN_MINI_LBL TRN_RGB(170, 174, 186)
#define TRN_GO TRN_RGB(80, 220, 120)
#define TRN_GOLD TRN_RGB(246, 200, 64)
#define TRN_ROOT TRN_RGB(255, 150, 40)
static const uint16_t TRN_GAMEC[TG_N] = {TRN_RGB(242, 96, 96), TRN_RGB(96, 152, 246), TRN_RGB(246, 200, 64)};
static const uint16_t TRN_MODEC[TM_N] = {TRN_RGB(96, 152, 246), TRN_RGB(96, 204, 128), TRN_RGB(242, 96, 96)};
static const char *const TRN_FB[] = {"", "YES!", "TOO EARLY", "MISSED", "OOPS", "TRY AGAIN"};
static const uint16_t TRN_FB_C[] = {0, TRN_RGB(80, 220, 120), TRN_RGB(246, 200, 64), TRN_RGB(242, 96, 96),
                                    TRN_RGB(255, 150, 40), TRN_RGB(255, 150, 40)};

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
static uint32_t trn_len(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}
/* d = a, then b (n bytes at most) */
static void trn_cat(char *d, uint32_t n, const char *a, const char *b)
{
    char *e = d + n - 1;
    while (a && *a && d < e)
        *d++ = *a++;
    while (b && *b && d < e)
        *d++ = *b++;
    *d = 0;
}

static uint32_t trn_hash_mem(uint32_t h, const void *p, uint32_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    while (n--)
        h = (h ^ *b++) * 16777619u;
    return h;
}

/* the largest face s fits w in (the L face has only capitals, figures, # + - . /) */
static const aafont_t *trn_face(const char *s, int32_t w)
{
    if (large_face_has(s) && ink_w(&AF_L, s) <= w)
        return &AF_L;
    return ink_w(&AF_M, s) <= w ? &AF_M : &AF_S;
}

static uint32_t trn_stars(void)
{
    uint32_t t = trn.total ? trn.total : 1u;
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

/* what every game shows: the left knobs, the knob squares off */
static void trn_view_common(trn_view_t *v)
{
    uint32_t vol = song.master_q12 * 100u / 4096u;
    trn_itoa(v->mv[0], vol > 100u ? 100u : vol);
    trn_cat(v->mv[0] + trn_len(v->mv[0]), 4, "%", 0);
    trn_cat(v->mv[1], sizeof v->mv[1], TRN_GAME[trn.game], 0);
    trn_itoa(v->mv[2], trn.speed[trn.game]);
    trn_cat(v->mv[3], sizeof v->mv[3], trn.game == TG_BAND ? tb_sound_name() : TRN_INST[trn.sound[trn.game] % TRN_NINST].name, 0);
    v->title = TRN_GAME[trn.game];
    v->tcol = TRN_GAMEC[trn.game];
    v->namec = TRN_SQ[0];
    v->name2c = TRN_SQ[1];
    v->barc = TRN_SQ[0];
}

static void trn_view_explore(trn_view_t *v)
{
    static const char *const SHAPE[TS_N] = {"ONE", "CHORD", "ARP"};
    trn_cat(v->big, sizeof v->big, TRN_NN[trn.root], 0);
    v->bigc = T_TEXT;
    if (trn.oct)
        trn_cat(v->sub, sizeof v->sub, trn.oct > 0 ? (trn.oct > 1 ? "OCT +2" : "OCT +1") : (trn.oct < -1 ? "OCT -2" : "OCT -1"), 0);
    v->subc = TRN_ROOT;
    trn_cat(v->name, sizeof v->name, TRN_NN[trn.root], 0);
    trn_cat(v->name2, sizeof v->name2, trn.minor ? "MINOR" : "MAJOR", trn.penta ? " PENTA" : "");
    v->sqn[0] = "ROOT";  trn_cat(v->sqv[0], 12, TRN_NN[trn.root], 0);
    v->sqn[1] = "SCALE"; trn_cat(v->sqv[1], 12, trn.minor ? "MINOR" : "MAJOR", 0); trn_cat(v->sqs[1], 12, trn.minor ? "SAD" : "HAPPY", 0);
    v->sqn[2] = "NOTES"; trn_cat(v->sqv[2], 12, trn.penta ? "PENTA" : "FULL", 0); trn_cat(v->sqs[2], 12, trn.penta ? "5 NOTES" : "7 NOTES", 0);
    v->sqn[3] = "STYLE"; trn_cat(v->sqv[3], 12, SHAPE[trn.shape % TS_N], 0);
    if (trn.shape == TS_ONE)
        trn_cat(v->sqs[3], 12, "NOTE", 0);
    v->sqon[0] = v->sqon[1] = v->sqon[2] = v->sqon[3] = 1;
}

static void trn_view_songs(trn_view_t *v)
{
    const trn_song_t *s = trn_cur_song();
    int32_t ah[2], tg = trn_target(ah, 2);
    uint32_t st = trn.state, np = trn_nparts();
    int fbon = trn.fb && fm1_ms - trn.fb_ms < 800u;
    v->title = TRN_MODE[trn.mode % TM_N];
    v->tcol = TRN_MODEC[trn.mode % TM_N];
    if (st == SS_COUNT) {
        int32_t bq = trn_beat_q16(), c = (trn_q16(trn.bound16) - trn.pos + bq - 1) / bq;
        trn_itoa(v->big, (uint32_t)(c > 0 ? c : 1));
        v->bigc = TRN_GOLD;
        trn_cat(v->fb, sizeof v->fb, "GET READY", 0);
    } else if (st == SS_REPLAY) {
        trn_cat(v->big, sizeof v->big, "YOU", 0);
        v->bigc = TRN_MODEC[TM_BEAT];
        trn_cat(v->fb, sizeof v->fb, "LISTEN!", 0);
    } else if (st == SS_DONE) {
        trn_cat(v->big, sizeof v->big, "YAY", 0);
        v->bigc = TRN_GOLD;
        v->stars = (uint8_t)(trn.mode == TM_WATCH ? 0u : trn_stars());
    } else if (tg >= 0) {
        trn_cat(v->big, sizeof v->big, TRN_NN[(TRN_KEY0 + (uint32_t)tg) % 12u], 0);
        v->bigc = TRN_GO;
    }
    if (st == SS_PLAY && fbon) {
        trn_cat(v->fb, sizeof v->fb, TRN_FB[trn.fb % 6u], 0);
        v->fbc = TRN_FB_C[trn.fb % 6u];
    }
    if (!v->fbc)
        v->fbc = T_MID;
    if (trn_cur_shift() && tg >= 0)
        trn_cat(v->sub, sizeof v->sub, trn_cur_shift() > 0 ? "HIGH: OCT+" : "LOW: OCT-", 0);
    v->subc = TRN_GOLD;
    trn_cat(v->name, sizeof v->name, s->name, 0);
    if (trn.part) {
        char *p = v->name2;
        trn_cat(p, sizeof v->name2, "PART ", 0);
        p = trn_itoa(p + 5, trn.part);
        trn_cat(p, 6, "/", 0);
        trn_itoa(p + 1, np);
    }
    {   /* how far into the part */
        uint16_t a, b, ua, bd;
        trn_range(trn.part, &a, &b, &ua, &bd);
        v->bar = (uint8_t)(b > a ? (uint32_t)(trn.idx > a ? trn.idx - a : 0u) * 16u / (uint32_t)(b - a) : 0u);
        if (st == SS_DONE || st == SS_REPLAY)
            v->bar = 16;
    }
    v->sqn[0] = "SONG";
    trn_itoa(v->sqv[0], trn.song + 1u);
    trn_cat(v->sqs[0], 12, "OF ", 0);
    trn_itoa(v->sqs[0] + 3, TRN_NSONG);
    v->sqn[1] = "PART";
    if (trn.part) {
        trn_itoa(v->sqv[1], trn.part);
        trn_cat(v->sqs[1], 12, "OF ", 0);
        trn_itoa(v->sqs[1] + 3, np);
    } else {
        trn_cat(v->sqv[1], 12, "ALL", 0);
    }
    v->sqn[2] = "LIGHTS";
    trn_itoa(v->sqv[2], trn.hint);
    trn_cat(v->sqs[2], 12, "AHEAD", 0);
    v->sqn[3] = "";
    v->sqon[0] = v->sqon[1] = v->sqon[2] = 1;
}

static void trn_view(trn_view_t *v)
{
    memset(v, 0, sizeof *v);
    trn_view_common(v);
    if (trn.game == TG_EXPLORE)
        trn_view_explore(v);
    else if (trn.game == TG_SONGS)
        trn_view_songs(v);
    else
        tb_view(v);
}

/* a left knob's small square: the 2 x 2 as on the panel (MASTER SELECT / PRESETS ALGORITHM) */
static void trn_mini(uint32_t i, const char *name, const char *val)
{
    int32_t x = 4 + 58 * (int32_t)(i & 1u), y = 4 + 54 * (int32_t)(i >> 1), w = 54, h = 50;
    const aafont_t *f = ink_w(&AF_M, val) <= w - 6 ? &AF_M : &AF_S;
    cv_rrect(x, y, w, h, 7, TRN_MINI, T_BG);
    cv_text_in(x, y + 4, w, &AF_S, name, TRN_MINI_LBL, TRN_MINI);
    cv_text_in(x, y + (f == &AF_M ? 24 : 26), w, f, val, T_TEXT, TRN_MINI);
}

/* a right knob's square: its name on top, the value big, a word under it */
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

static void trn_draw(void)
{
    trn_view_t v;
    uint32_t h, i;
    char fit[28];
    trn_view(&v);
    /* the top: the left knobs (2 x 2); the way, what key we're on, how it went */
    h = trn_hash_mem(1u, &v, (uint32_t)((const char *)&v.chip - (const char *)&v));
    if (trn.force || h != trn.sig[0]) {
        static const char *const MINI[4] = {"VOLUME", "GAME", "SPEED", "SOUND"};
        trn.sig[0] = h;
        cv_begin(240, 112, T_BG);
        for (i = 0; i < 4u; i++)
            trn_mini(i, MINI[i], v.mv[i]);
        cv_text_in(122, 6, 114, &AF_S, v.title, v.tcol, T_BG);
        if (v.big[0]) {
            const aafont_t *f = trn_face(v.big, 112);
            cv_text_in(122, f == &AF_L ? 24 : 32, 114, f, v.big, v.bigc, T_BG);
        }
        if (v.stars) {
            for (i = 0; i < 3u; i++)
                trn_disc(157 + 22 * (int32_t)i, 76, 8, i < v.stars ? TRN_GOLD : T_DIM);
        } else if (v.fb[0]) {
            cv_text_in(122, 66, 114, ink_w(&AF_M, v.fb) <= 112 ? &AF_M : &AF_S, v.fb, v.fbc, T_BG);
        }
        if (v.sub[0])
            cv_text_in(122, 90, 114, &AF_S, v.sub, v.subc, T_BG);
        cv_blit(0, 0);
    }
    /* the middle: BAND's parts; the song (KNOB 1's colour) and its part (KNOB 2's) by their squares; how far */
    h = trn_hash_mem(2u, &v.chip, (uint32_t)((const char *)&v.sqn - (const char *)&v.chip));
    if (trn.force || h != trn.sig[1]) {
        int32_t x = 6, w2 = v.name2[0] ? ink_w(&AF_S, v.name2) + 10 : 0;
        trn.sig[1] = h;
        cv_begin(240, 56, T_BG);
        if (v.nchip) {
            int32_t n = v.nchip, gap = 4, wid = (232 - gap * (n - 1)) / n, cx = 4;
            for (i = 0; i < v.nchip; i++, cx += wid + gap) {
                cv_rrect(cx, 2, wid, 18, 5, v.chipc[i], T_BG);
                cv_text_in(cx, 2 + CAP_IN(S, 18), wid, &AF_S, v.chip[i], TRN_INK, v.chipc[i]);
            }
        }
        if (v.name[0]) {
            text_fit(fit, sizeof fit, v.name, &AF_M, 228 - w2);
            x = cv_text(x, 26, &AF_M, fit, v.namec);
        }
        if (v.name2[0])
            cv_text(x + 10, 29, &AF_S, v.name2, v.name2c);
        cv_rrect(4, 49, 232, 5, 2, T_RAISE, T_BG);
        if (v.bar)
            cv_rrect(4, 49, (int32_t)(232u * (v.bar > 16 ? 16 : v.bar) / 16u), 5, 2, v.barc, T_BG);
        cv_blit(0, 112);
    }
    /* the bottom: the four knobs' squares (rule 1) */
    h = trn_hash_mem(3u, &v.sqn, sizeof v - (uint32_t)((const char *)&v.sqn - (const char *)&v));
    if (trn.force || h != trn.sig[2]) {
        trn.sig[2] = h;
        cv_begin(240, 72, T_BG);
        for (i = 0; i < 4u; i++)
            trn_square(i, v.sqn[i] ? v.sqn[i] : "", v.sqv[i], v.sqs[i], v.sqon[i]);
        cv_blit(0, 168);
    }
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
    trn.hint = 1;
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

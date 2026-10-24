/* SPDX-License-Identifier: GPL-3.0-only */
/* The BAND game's songs (trainer_band.c). A song: its name, tempo, parts (up to 4, learned in this order). A part:
 * TRN_PART(name, drums, engine, preset, octave, steps, events): a Felucca sound (engines.c index, its preset), the
 * loop's length in sixteenths, and its events as (step, key, length) triples by step. The key is the one the kid
 * plays (MIDI 53 F3 .. 79 G5); it sounds `octave` octaves away (a bass an octave down). Drums: the white keys are
 * SLOOP's sixteen sounds (F3 kick, A3 snare, C4 hat ..), the sound Felucca's DRUM kit's GM note. Events on the same
 * step are played together. tools/addband.py adds a song from a SLOOP song or backup file. */

/* an original beginner loop: two bars, C G Am G */
static const uint8_t B_FIRST_DRUMS[] = {0,53,1, 4,57,1, 8,53,1, 12,57,1, 16,53,1, 20,57,1, 24,53,1, 28,57,1};
static const uint8_t B_FIRST_BASS[] = {0,60,8, 8,55,8, 16,57,8, 24,55,8};
static const uint8_t B_FIRST_MELODY[] = {0,64,4, 4,67,4, 8,71,4, 12,67,4, 16,69,4, 20,72,4, 24,71,4, 28,67,4};

/* song-2026-10-24.sloopsong, section A (addband.py) */
static const uint8_t B_SLOOP_A_DRUMS[] = {0,53,1, 0,60,1, 2,60,1, 4,57,1, 4,60,1, 6,60,1, 8,53,1, 8,60,1, 10,60,1, 12,57,1, 12,60,1, 14,60,1, 16,53,1, 16,60,1, 18,60,1, 20,57,1, 20,60,1, 22,60,1, 24,53,1, 24,60,1, 26,60,1, 28,57,1, 28,60,1, 30,60,1,};
static const uint8_t B_SLOOP_A_BASS[] = {0,69,2, 2,65,2, 4,67,2, 6,69,2, 8,64,2, 10,62,2, 12,60,2, 14,62,2,};
static const uint8_t B_SLOOP_A_MELODY[] = {0,68,1, 6,67,1, 16,65,1, 22,67,1,};

/* song-2026-10-24.sloopsong, section B (addband.py) */
static const uint8_t B_SLOOP_B_DRUMS[] = {0,53,1, 0,60,1, 2,60,1, 4,57,1, 4,60,1, 6,53,1, 6,60,1, 8,60,1, 10,53,1, 10,60,1, 12,57,1, 12,60,1, 14,60,1, 16,53,1, 16,60,1, 18,60,1, 19,53,1, 20,57,1, 20,60,1, 22,53,1, 22,60,1, 24,60,1, 26,53,1, 26,60,1, 28,57,1, 28,60,1, 29,53,1, 30,60,1, 31,53,1,};
static const uint8_t B_SLOOP_B_BASS[] = {0,69,12, 12,76,2, 14,69,1, 15,67,14, 32,64,12, 44,68,4, 48,69,8, 56,72,4, 60,71,4,};
static const uint8_t B_SLOOP_B_MELODY[] = {0,76,1, 3,72,1, 6,71,1, 9,72,1, 12,71,1, 14,69,1, 16,77,1, 19,74,1, 22,72,1, 25,74,1, 28,72,1, 30,71,1, 32,74,1, 35,71,1, 38,69,1, 41,71,1, 44,69,1, 46,68,1, 48,72,1, 50,71,1, 52,69,1, 54,68,1, 56,69,1, 58,68,1, 60,65,1, 62,64,1,};

static const trn_band_t TRN_BANDS[] = {
    {"FIRST BAND", 100, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 32, B_FIRST_DRUMS),
                            TRN_PART("BASS", 0, 0, 7, -1, 32, B_FIRST_BASS),
                            TRN_PART("MELODY", 0, 12, 0, 0, 32, B_FIRST_MELODY)}},
    {"SLOOP A", 120, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 32, B_SLOOP_A_DRUMS),
                      TRN_PART("BASS", 0, 0, 7, -2, 16, B_SLOOP_A_BASS),
                      TRN_PART("MELODY", 0, 0, 1, 0, 32, B_SLOOP_A_MELODY)}},
    {"SLOOP B", 118, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 32, B_SLOOP_B_DRUMS),
                      TRN_PART("BASS", 0, 0, 7, -2, 64, B_SLOOP_B_BASS),
                      TRN_PART("MELODY", 0, 9, 1, 1, 64, B_SLOOP_B_MELODY)}},
    /* addband.py: new songs go here */
};

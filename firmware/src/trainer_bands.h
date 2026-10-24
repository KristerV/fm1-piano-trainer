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

/* song-2026-10-24.sloopsong, section A (addband.py): BILLIE JEAN, as played in SLOOP */
static const uint8_t B_SLOOP_A_DRUMS[] = {0,53,1, 0,60,1, 2,60,1, 4,57,1, 4,60,1, 6,60,1, 8,53,1, 8,60,1, 10,60,1, 12,57,1, 12,60,1, 14,60,1, 16,53,1, 16,60,1, 18,60,1, 20,57,1, 20,60,1, 22,60,1, 24,53,1, 24,60,1, 26,60,1, 28,57,1, 28,60,1, 30,60,1,};
static const uint8_t B_SLOOP_A_BASS[] = {0,69,2, 2,65,2, 4,67,2, 6,69,2, 8,64,2, 10,62,2, 12,60,2, 14,62,2,};
static const uint8_t B_SLOOP_A_MELODY[] = {0,65,1, 6,67,1, 16,68,1, 22,67,1,};   /* (from SLOOP's bar 2) */

/* song-2026-10-24.sloopsong, section B (addband.py) */
static const uint8_t B_SLOOP_B_DRUMS[] = {0,53,1, 0,60,1, 2,60,1, 4,57,1, 4,60,1, 6,53,1, 6,60,1, 8,60,1, 10,53,1, 10,60,1, 12,57,1, 12,60,1, 14,60,1, 16,53,1, 16,60,1, 18,60,1, 19,53,1, 20,57,1, 20,60,1, 22,53,1, 22,60,1, 24,60,1, 26,53,1, 26,60,1, 28,57,1, 28,60,1, 29,53,1, 30,60,1, 31,53,1,};
static const uint8_t B_SLOOP_B_BASS[] = {0,69,12, 12,76,2, 14,69,1, 15,67,14, 32,64,12, 44,68,4, 48,69,8, 56,72,4, 60,71,4,};
static const uint8_t B_SLOOP_B_MELODY[] = {0,76,1, 3,72,1, 6,71,1, 9,72,1, 12,71,1, 14,69,1, 16,77,1, 19,74,1, 22,72,1, 25,74,1, 28,72,1, 30,71,1, 32,74,1, 35,71,1, 38,69,1, 41,71,1, 44,69,1, 46,68,1, 48,72,1, 50,71,1, 52,69,1, 54,68,1, 56,69,1, 58,68,1, 60,65,1, 62,64,1,};

/* makebands.py: begin */
static const uint8_t B_ROCK_N_ROLL_DRUMS[] = {0,53,1, 0,60,1, 2,60,1, 4,57,1, 4,60,1, 6,60,1, 8,53,1, 8,60,1, 10,60,1, 12,57,1, 12,60,1, 14,60,1,};
static const uint8_t B_ROCK_N_ROLL_BASS[] = {0,60,2, 2,64,2, 4,67,2, 6,69,2, 8,70,2, 10,69,2, 12,67,2, 14,64,2, 16,60,2, 18,64,2, 20,67,2, 22,69,2, 24,70,2, 26,69,2, 28,67,2, 30,64,2, 32,60,2, 34,64,2, 36,67,2, 38,69,2, 40,70,2, 42,69,2, 44,67,2, 46,64,2, 48,60,2, 50,64,2, 52,67,2, 54,69,2, 56,70,2, 58,69,2, 60,67,2, 62,64,2, 64,60,2, 66,64,2, 68,67,2, 70,69,2, 72,70,2, 74,69,2, 76,67,2, 78,64,2, 80,60,2, 82,64,2, 84,67,2, 86,69,2, 88,70,2, 90,69,2, 92,67,2, 94,64,2, 96,60,2, 98,64,2, 100,67,2, 102,69,2, 104,70,2, 106,69,2, 108,67,2, 110,64,2, 112,55,2, 114,59,2, 116,62,2, 118,64,2, 120,65,2, 122,64,2, 124,62,2, 126,59,2,};
static const uint8_t B_ROCK_N_ROLL_MELODY[] = {4,60,4, 8,64,4, 12,65,4, 16,67,16, 36,60,4, 40,64,4, 44,65,4, 48,67,16, 68,60,4, 72,64,4, 76,65,4, 80,67,8, 88,64,8, 96,60,8, 104,64,8, 112,62,16,};
static const uint8_t B_REGGAE_DRUMS[] = {2,60,1, 6,60,1, 8,53,1, 8,65,1, 10,60,1, 14,60,1,};
static const uint8_t B_REGGAE_BASS[] = {0,60,6, 8,64,2, 10,67,2, 16,60,6, 24,64,2, 26,67,2, 32,53,6, 40,57,2, 42,60,2, 48,60,6, 56,64,2, 58,67,2, 64,60,6, 72,64,2, 74,67,2, 80,55,6, 88,59,2, 90,62,2, 96,60,6, 104,64,2, 106,67,2, 112,60,6, 120,64,2, 122,67,2,};
static const uint8_t B_REGGAE_MELODY[] = {0,60,4, 4,64,4, 8,67,6, 14,64,2, 16,67,4, 20,69,4, 24,67,8, 32,64,4, 36,67,4, 40,69,8, 48,67,16, 64,64,4, 68,67,4, 72,67,6, 78,64,2, 80,65,4, 84,64,4, 88,62,8, 96,60,4, 100,62,4, 104,64,6, 110,62,2, 112,60,16,};
static const uint8_t B_HIP_HOP_DRUMS[] = {0,53,1, 0,60,1, 2,60,1, 4,57,1, 4,60,1, 6,60,1, 8,60,1, 10,53,1, 10,60,1, 12,57,1, 12,60,1, 14,60,1,};
static const uint8_t B_HIP_HOP_BASS[] = {0,62,6, 8,62,2, 12,62,4, 16,57,6, 24,57,2, 28,64,4, 32,62,6, 40,62,2, 44,62,4, 48,53,6, 56,53,2, 60,60,4,};
static const uint8_t B_HIP_HOP_MELODY[] = {0,62,2, 2,64,2, 4,65,2, 6,67,2, 8,69,2, 10,65,2, 12,69,4, 16,68,2, 18,64,2, 20,68,4, 24,67,2, 26,63,2, 28,67,4, 32,62,2, 34,64,2, 36,65,2, 38,67,2, 40,69,2, 42,65,2, 44,69,2, 46,74,2, 48,72,2, 50,69,2, 52,65,2, 54,69,2, 56,72,8,};
static const uint8_t B_LATIN_DRUMS[] = {0,53,1, 0,76,1, 2,76,1, 4,65,1, 4,76,1, 6,76,1, 8,53,1, 8,76,1, 10,76,1, 12,65,1, 12,76,1, 14,76,1,};
static const uint8_t B_LATIN_BASS[] = {0,60,4, 8,55,4, 16,60,4, 24,55,4, 32,55,4, 40,62,4, 48,60,4, 56,55,4,};
static const uint8_t B_LATIN_MELODY[] = {0,67,2, 2,67,2, 4,67,2, 6,72,6, 12,76,4, 16,67,2, 18,67,2, 20,67,2, 22,72,6, 28,76,4, 32,72,2, 34,72,2, 36,71,2, 38,71,2, 40,69,2, 42,69,2, 44,67,4, 48,67,8,};
static const uint8_t B_DISCO_DRUMS[] = {0,53,1, 2,62,1, 4,53,1, 4,59,1, 6,62,1, 8,53,1, 10,62,1, 12,53,1, 12,59,1, 14,62,1,};
static const uint8_t B_DISCO_BASS[] = {0,60,2, 2,72,2, 4,60,2, 6,72,2, 8,60,2, 10,72,2, 12,60,2, 14,72,2, 16,55,2, 18,67,2, 20,55,2, 22,67,2, 24,55,2, 26,67,2, 28,55,2, 30,67,2, 32,60,2, 34,72,2, 36,60,2, 38,72,2, 40,60,2, 42,72,2, 44,60,2, 46,72,2, 48,55,2, 50,67,2, 52,55,2, 54,67,2, 56,55,2, 58,67,2, 60,55,2, 62,67,2,};
static const uint8_t B_DISCO_MELODY[] = {0,60,2, 2,62,2, 4,64,2, 6,67,2, 8,67,3, 11,69,1, 12,67,2, 14,64,2, 16,60,3, 19,62,1, 20,64,2, 22,64,2, 24,62,2, 26,60,2, 28,62,4, 32,60,2, 34,62,2, 36,64,2, 38,67,2, 40,67,3, 43,69,1, 44,67,2, 46,64,2, 48,60,3, 51,62,1, 52,64,2, 54,64,2, 56,62,2, 58,62,2, 60,60,4,};
static const uint8_t B_WALTZ_DRUMS[] = {0,53,1, 4,60,1, 8,60,1,};
static const uint8_t B_WALTZ_BASS[] = {0,60,4, 12,60,4, 24,55,4, 36,55,4, 48,60,4, 60,60,4, 72,53,4, 84,55,4, 96,60,4,};
static const uint8_t B_WALTZ_MELODY[] = {8,67,3, 11,67,1, 12,69,4, 16,67,4, 20,72,4, 24,71,8, 32,67,3, 35,67,1, 36,69,4, 40,67,4, 44,74,4, 48,72,8, 56,67,3, 59,67,1, 60,79,4, 64,76,4, 68,72,4, 72,71,4, 76,69,4, 80,77,3, 83,77,1, 84,76,4, 88,72,4, 92,74,4, 96,72,8,};
/* makebands.py: end */

static const trn_band_t TRN_BANDS[] = {
    {"FIRST BAND", 100, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 32, B_FIRST_DRUMS),
                            TRN_PART("BASS", 0, 0, 7, -1, 32, B_FIRST_BASS),
                            TRN_PART("MELODY", 0, 12, 0, 0, 32, B_FIRST_MELODY)}},
    /* makebands.py: begin */
    {"ROCK N ROLL", 110, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 16, B_ROCK_N_ROLL_DRUMS),
                          TRN_PART("BASS", 0, 12, 2, -1, 128, B_ROCK_N_ROLL_BASS),
                          TRN_PART("MELODY", 0, 0, 9, 0, 128, B_ROCK_N_ROLL_MELODY)}},
    {"REGGAE", 80, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 16, B_REGGAE_DRUMS),
                     TRN_PART("BASS", 0, 0, 7, -1, 128, B_REGGAE_BASS),
                     TRN_PART("MELODY", 0, 7, 0, 0, 128, B_REGGAE_MELODY)}},
    {"HIP HOP", 90, 3, {TRN_PART("DRUMS", 1, 10, 1, 0, 16, B_HIP_HOP_DRUMS),
                      TRN_PART("BASS", 0, 0, 7, -1, 64, B_HIP_HOP_BASS),
                      TRN_PART("MELODY", 0, 12, 0, 0, 64, B_HIP_HOP_MELODY)}},
    {"LATIN", 100, 3, {TRN_PART("DRUMS", 1, 10, 3, 0, 16, B_LATIN_DRUMS),
                    TRN_PART("BASS", 0, 0, 7, -1, 64, B_LATIN_BASS),
                    TRN_PART("MELODY", 0, 9, 1, 0, 64, B_LATIN_MELODY)}},
    {"DISCO", 115, 3, {TRN_PART("DRUMS", 1, 10, 2, 0, 16, B_DISCO_DRUMS),
                    TRN_PART("BASS", 0, 12, 2, -1, 64, B_DISCO_BASS),
                    TRN_PART("MELODY", 0, 0, 11, 0, 64, B_DISCO_MELODY)}},
    {"WALTZ", 110, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 12, B_WALTZ_DRUMS),
                    TRN_PART("BASS", 0, 0, 7, -1, 108, B_WALTZ_BASS),
                    TRN_PART("MELODY", 0, 12, 1, 0, 108, B_WALTZ_MELODY)}, 3},
    /* makebands.py: end */
    {"BILLIE JEAN", 120, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 32, B_SLOOP_A_DRUMS),
                      TRN_PART("BASS", 0, 0, 7, -2, 16, B_SLOOP_A_BASS),
                      TRN_PART("MELODY", 0, 0, 1, 0, 32, B_SLOOP_A_MELODY)}},
    {"SLOOP B", 118, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 32, B_SLOOP_B_DRUMS),
                      TRN_PART("BASS", 0, 0, 7, -2, 64, B_SLOOP_B_BASS),
                      TRN_PART("MELODY", 0, 9, 1, 1, 64, B_SLOOP_B_MELODY)}},
    /* addband.py: new songs go here */
};

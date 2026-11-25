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
static const uint8_t B_ROCK_DRUMS[] = {0,53,1, 0,60,1, 2,60,1, 4,57,1, 4,60,1, 6,60,1, 8,53,1, 8,60,1, 10,53,1, 10,60,1, 12,57,1, 12,60,1, 14,60,1,};
static const uint8_t B_ROCK_BASS[] = {0,57,2, 2,57,2, 4,57,2, 6,57,2, 8,57,2, 10,57,2, 12,57,2, 14,57,2, 16,53,2, 18,53,2, 20,53,2, 22,53,2, 24,53,2, 26,53,2, 28,53,2, 30,53,2, 32,60,2, 34,60,2, 36,60,2, 38,60,2, 40,60,2, 42,60,2, 44,60,2, 46,60,2, 48,55,2, 50,55,2, 52,55,2, 54,55,2, 56,55,2, 58,55,2, 60,55,2, 62,55,2,};
static const uint8_t B_ROCK_KEYS[] = {0,57,8, 0,60,8, 0,64,8, 8,57,8, 8,60,8, 8,64,8, 16,53,8, 16,57,8, 16,60,8, 24,53,8, 24,57,8, 24,60,8, 32,60,8, 32,64,8, 32,67,8, 40,60,8, 40,64,8, 40,67,8, 48,55,8, 48,59,8, 48,62,8, 56,55,8, 56,59,8, 56,62,8,};
static const uint8_t B_FUNK_DRUMS[] = {0,53,1, 0,60,1, 2,60,1, 3,53,1, 4,57,1, 4,60,1, 6,60,1, 8,60,1, 10,53,1, 10,60,1, 12,57,1, 12,60,1, 14,60,1,};
static const uint8_t B_FUNK_BASS[] = {0,64,2, 3,64,1, 6,76,1, 8,74,2, 12,67,1, 13,69,1, 14,71,2, 16,64,2, 19,64,1, 22,76,1, 24,74,2, 27,71,1, 29,69,1, 30,67,2,};
static const uint8_t B_FUNK_KEYS[] = {2,64,1, 2,67,1, 2,71,1, 6,64,1, 6,67,1, 6,71,1, 12,64,2, 12,67,2, 12,71,2, 18,64,1, 18,67,1, 18,71,1, 22,64,1, 22,67,1, 22,71,1, 28,64,2, 28,67,2, 28,71,2,};
static const uint8_t B_HIP_HOP_DRUMS[] = {0,53,1, 0,60,1, 2,60,1, 4,57,1, 4,60,1, 6,60,1, 7,53,1, 8,60,1, 10,53,1, 10,60,1, 12,57,1, 12,60,1, 14,60,1,};
static const uint8_t B_HIP_HOP_BASS[] = {0,62,6, 8,62,2, 10,65,2, 12,69,4, 16,57,6, 24,57,2, 26,60,2, 28,64,4,};
static const uint8_t B_HIP_HOP_KEYS[] = {0,62,16, 0,65,16, 0,69,16, 16,57,16, 16,60,16, 16,64,16,};
static const uint8_t B_REGGAETON_DRUMS[] = {0,53,1, 3,57,1, 4,53,1, 6,57,1, 8,53,1, 11,57,1, 12,53,1, 14,57,1,};
static const uint8_t B_REGGAETON_BASS[] = {0,57,3, 3,57,3, 6,57,2, 8,57,3, 11,57,3, 14,57,2, 16,53,3, 19,53,3, 22,53,2, 24,53,3, 27,53,3, 30,53,2, 32,60,3, 35,60,3, 38,60,2, 40,60,3, 43,60,3, 46,60,2, 48,55,3, 51,55,3, 54,55,2, 56,55,3, 59,55,3, 62,55,2,};
static const uint8_t B_REGGAETON_KEYS[] = {0,57,16, 0,60,16, 0,64,16, 16,53,16, 16,57,16, 16,60,16, 32,60,16, 32,64,16, 32,67,16, 48,55,16, 48,59,16, 48,62,16,};
static const uint8_t B_BOSSA_NOVA_DRUMS[] = {0,53,1, 0,60,1, 0,65,1, 2,60,1, 3,65,1, 4,60,1, 6,53,1, 6,60,1, 6,65,1, 8,53,1, 8,60,1, 10,60,1, 10,65,1, 12,60,1, 13,65,1, 14,53,1, 14,60,1,};
static const uint8_t B_BOSSA_NOVA_BASS[] = {0,62,6, 6,57,2, 8,62,6, 14,57,2, 16,55,6, 22,62,2, 24,55,6, 30,62,2, 32,60,6, 38,55,2, 40,60,6, 46,55,2, 48,60,6, 54,55,2, 56,60,6, 62,55,2,};
static const uint8_t B_BOSSA_NOVA_KEYS[] = {0,62,6, 0,65,6, 0,69,6, 6,62,10, 6,65,10, 6,69,10, 16,55,6, 16,59,6, 16,62,6, 22,55,10, 22,59,10, 22,62,10, 32,60,6, 32,64,6, 32,67,6, 38,60,10, 38,64,10, 38,67,10, 48,60,6, 48,64,6, 48,67,6, 54,60,10, 54,64,10, 54,67,10,};
static const uint8_t B_DISCO_DRUMS[] = {0,53,1, 2,62,1, 4,53,1, 4,59,1, 6,62,1, 8,53,1, 10,62,1, 12,53,1, 12,59,1, 14,62,1,};
static const uint8_t B_DISCO_BASS[] = {0,57,2, 2,69,2, 4,57,2, 6,69,2, 8,57,2, 10,69,2, 12,57,2, 14,69,2, 16,62,2, 18,74,2, 20,62,2, 22,74,2, 24,62,2, 26,74,2, 28,62,2, 30,74,2,};
static const uint8_t B_DISCO_KEYS[] = {0,57,16, 0,60,16, 0,64,16, 16,62,16, 16,65,16, 16,69,16,};
static const uint8_t B_REGGAE_DRUMS[] = {2,60,1, 6,60,1, 8,53,1, 8,65,1, 10,60,1, 14,60,1,};
static const uint8_t B_REGGAE_BASS[] = {0,60,6, 8,64,2, 10,67,2, 16,53,6, 24,57,2, 26,60,2, 32,55,6, 40,59,2, 42,62,2, 48,53,6, 56,57,2, 58,60,2,};
static const uint8_t B_REGGAE_KEYS[] = {4,60,2, 4,64,2, 4,67,2, 12,60,2, 12,64,2, 12,67,2, 20,53,2, 20,57,2, 20,60,2, 28,53,2, 28,57,2, 28,60,2, 36,55,2, 36,59,2, 36,62,2, 44,55,2, 44,59,2, 44,62,2, 52,53,2, 52,57,2, 52,60,2, 60,53,2, 60,57,2, 60,60,2,};
/* makebands.py: end */

static const trn_band_t TRN_BANDS[] = {
    {"FIRST BAND", 100, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 32, B_FIRST_DRUMS),
                            TRN_PART("BASS", 0, 0, 7, -1, 32, B_FIRST_BASS),
                            TRN_PART("MELODY", 0, 12, 0, 0, 32, B_FIRST_MELODY)}, 0, 0, 0},
    /* makebands.py: begin */
    {"ROCK", 115, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 16, B_ROCK_DRUMS),
                   TRN_PART("BASS", 0, 12, 2, -1, 64, B_ROCK_BASS),
                   TRN_PART("KEYS", 0, 4, 0, 0, 64, B_ROCK_KEYS)}, 0, 9, 1},
    {"FUNK", 100, 3, {TRN_PART("DRUMS", 1, 10, 2, 0, 16, B_FUNK_DRUMS),
                   TRN_PART("BASS", 0, 12, 2, -2, 32, B_FUNK_BASS),
                   TRN_PART("KEYS", 0, 12, 0, 0, 32, B_FUNK_KEYS)}, 0, 4, 1},
    {"HIP HOP", 88, 3, {TRN_PART("DRUMS", 1, 10, 1, 0, 16, B_HIP_HOP_DRUMS),
                      TRN_PART("BASS", 0, 0, 7, -1, 32, B_HIP_HOP_BASS),
                      TRN_PART("KEYS", 0, 12, 0, 0, 32, B_HIP_HOP_KEYS)}, 0, 2, 1},
    {"REGGAETON", 95, 3, {TRN_PART("DRUMS", 1, 10, 1, 0, 16, B_REGGAETON_DRUMS),
                        TRN_PART("BASS", 0, 0, 7, -1, 64, B_REGGAETON_BASS),
                        TRN_PART("KEYS", 0, 0, 1, 0, 64, B_REGGAETON_KEYS)}, 0, 9, 1},
    {"BOSSA NOVA", 125, 3, {TRN_PART("DRUMS", 1, 10, 3, 0, 16, B_BOSSA_NOVA_DRUMS),
                         TRN_PART("BASS", 0, 0, 7, -1, 64, B_BOSSA_NOVA_BASS),
                         TRN_PART("KEYS", 0, 12, 0, 0, 64, B_BOSSA_NOVA_KEYS)}, 0, 0, 0},
    {"DISCO", 120, 3, {TRN_PART("DRUMS", 1, 10, 2, 0, 16, B_DISCO_DRUMS),
                    TRN_PART("BASS", 0, 12, 2, -1, 32, B_DISCO_BASS),
                    TRN_PART("KEYS", 0, 0, 11, 0, 32, B_DISCO_KEYS)}, 0, 9, 1},
    {"REGGAE", 78, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 16, B_REGGAE_DRUMS),
                     TRN_PART("BASS", 0, 0, 7, -1, 64, B_REGGAE_BASS),
                     TRN_PART("KEYS", 0, 7, 0, 0, 64, B_REGGAE_KEYS)}, 0, 0, 0},
    /* makebands.py: end */
    {"BILLIE JEAN", 120, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 32, B_SLOOP_A_DRUMS),
                      TRN_PART("BASS", 0, 0, 7, -2, 16, B_SLOOP_A_BASS),
                      TRN_PART("MELODY", 0, 0, 1, 0, 32, B_SLOOP_A_MELODY)}, 0, 9, 1},
    {"SLOOP B", 118, 3, {TRN_PART("DRUMS", 1, 10, 0, 0, 32, B_SLOOP_B_DRUMS),
                      TRN_PART("BASS", 0, 0, 7, -2, 64, B_SLOOP_B_BASS),
                      TRN_PART("MELODY", 0, 9, 1, 1, 64, B_SLOOP_B_MELODY)}, 0, 9, 1},
    /* addband.py: new songs go here */
};

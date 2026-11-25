/* SPDX-License-Identifier: GPL-3.0-only */
/* (game_test_base.h: the includes and set-up the game's host tests share)
 * The beat game (firmware/src/game.c) on the host: scripted players press keys, the audio blocks run (events_block,
 * the real mix), and the test checks what the game makes of it: a loop found when something is played twice, a part
 * saved when the other player copies it, AGAIN when they don't, the band won after four parts, SOLO's YES.
 * Optional: argv[1] a WAV of the whole duo game. */
#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>
#include <time.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#define __attribute__(x)
#define memset felucca_memset
#define memcpy felucca_memcpy
#define memcmp felucca_memcmp
#include "felucca_tables.h"
#include "../firmware/src/libc.c"
#undef memset
#undef memcpy
#undef memcmp
static struct { volatile uint32_t notes, buttons; } fm1_in;
static volatile uint32_t fm1_remote_btn;
static void fm1_irq_off(void) {}
static void fm1_irq_on(void) {}
#include "../firmware/src/core.h"
#include "../firmware/src/cpu1.h"
#include "cpu1_host.c"
#include "../firmware/src/engines.c"
#include "../firmware/src/drums.c"
#include "../firmware/src/params.c"
#include "../firmware/src/voice.c"
#include "../firmware/src/slicer.c"
#include "../firmware/src/fx.c"
static void fm1_delay_ms(uint32_t ms) { (void)ms; }
#include "../firmware/src/usb.c"
#include "../firmware/src/midi_uart.c"
#if FELUCCA_ARRANGER
#include "../firmware/src/arranger.c"
#endif
#include "../firmware/src/seq.c"

static void host_set_preset(track_t *t, const char *name)
{
    uint32_t e, k;
    for (e = 0; e < NENGINES; e++)
        for (k = 0; k < ENGINES[e]->npresets; k++)
            if (str_eq(ENGINES[e]->presets[k].name, name)) {
                const preset_t *p = &ENGINES[e]->presets[k];
                uint32_t i;
                t->eng_req = t->engine = (uint8_t)e;
                t->preset = (uint8_t)k;
                for (i = 0; i < 8u; i++)
                    t->p[P_E0 + i] = p->e[i];
                t->p[P_ATK] = p->env[0];
                t->p[P_DEC] = p->env[1];
                t->p[P_SUS] = p->env[2];
                t->p[P_REL] = p->env[3];
                t->p[P_VOICE] = p->mono ? V_LEGATO : V_POLY;
                t->p[P_ED_FX] = preset_trim(e, k);
                return;
            }
}
static void host_init(void)
{
    uint32_t i, k;
    for (i = 0; i < G_COUNT; i++)
        song.g[i] = GP[i].def;
    for (k = 0; k < NTRK; k++) {
        for (i = 0; i < P_E0; i++)
            trk[k].p[i] = TP[i].def;
        steps_clear(&trk[k]);
    }
    song.master_q12 = 4096;
    host_set_preset(&trk[0], "FUNK BASS");
    host_set_preset(&trk[1], "MUTED GTR");
    host_set_preset(&trk[2], "SOUL OOH");
    song.g[G_BPM] = 90;
}

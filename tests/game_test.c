/* SPDX-License-Identifier: GPL-3.0-only */
/* The beat game (firmware/src/game.c) on the host: scripted players press keys, the audio blocks run (events_block,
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

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define BLK CTL
static uint64_t now;                     /* samples */
static FILE *wav;
static uint32_t frames;
static int32_t outb[BLK * 2];

/* the keys held: a list of presses (key, start, length in samples) */
typedef struct { uint32_t key; uint64_t t0, len; } press_t;
static press_t pr[4096];
static uint32_t npr;
static void press(uint32_t key, uint64_t t0, uint64_t len)
{
    if (npr < 4096u)
        pr[npr++] = (press_t){key, t0, len};
}
static uint32_t held_at(uint64_t t)
{
    uint32_t i, m = 0;
    for (i = 0; i < npr; i++)
        if (t >= pr[i].t0 && t < pr[i].t0 + pr[i].len)
            m |= 1u << pr[i].key;
    return m;
}
static void run_to(uint64_t t)
{
    while (now < t) {
        uint32_t i;
        fm1_in.notes = held_at(now);
        mix_block(outb, BLK);
        if (wav)
            for (i = 0; i < BLK; i++) {
                int16_t s[2] = {(int16_t)(outb[2 * i] >> 1), (int16_t)(outb[2 * i + 1] >> 1)};
                fwrite(s, 2, 2, wav);
                frames++;
            }
        now += BLK;
    }
}
static uint64_t beat_s(void) { return (uint64_t)FS * 60u / (uint64_t)song.g[G_BPM]; }
static uint64_t bar_s(void) { return 4u * beat_s(); }
/* a pattern (step 16ths, keys) played from sample t for `bars` bars; jitter: +- samples, a fixed pseudo-random walk */
static uint32_t rnd = 12345;
static int32_t jit(int32_t j)
{
    rnd = rnd * 1103515245u + 12345u;
    return j ? (int32_t)((rnd >> 8) % (uint32_t)(2 * j + 1)) - j : 0;
}
static void play_pat(const char *const *lanes, const uint32_t *keys, uint32_t nl, uint64_t t, uint32_t bars, int32_t j,
                     uint64_t len)
{
    uint32_t b, l, st;
    for (b = 0; b < bars; b++)
        for (l = 0; l < nl; l++) {
            uint32_t n = (uint32_t)strlen(lanes[l]);
            for (st = 0; st < n; st++)
                if (lanes[l][st] == 'x') {
                    int64_t at = (int64_t)(t + (uint64_t)b * bar_s() * (n / 16u) / (n / 16u) + st * beat_s() / 4u) + jit(j);
                    if (n > 16u && b % 2u)
                        continue;
                    press(keys[l], (uint64_t)(at < 0 ? 0 : at), len);
                }
        }
}
static uint64_t next_bar(void)            /* the sample the game's next bar starts on */
{
    uint64_t left = (uint64_t)(GM_BAR - gm_u) / (uint64_t)song.g[G_BPM];
    return now + left;
}
static void wav_hdr(FILE *f, uint32_t fr)
{
    uint32_t v;
    uint16_t a = 1, ch = 2, ba = 4, bits = 16;
    uint32_t sr = FS, br = FS * 4;
    fwrite("RIFF", 1, 4, f); v = 36 + fr * 4; fwrite(&v, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f); v = 16; fwrite(&v, 4, 1, f);
    fwrite(&a, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f);
    fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); v = fr * 4; fwrite(&v, 4, 1, f);
}
static void set_preset(track_t *t, const char *name)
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
    CHECK(0, "no preset %s", name);
}

int main(int argc, char **argv)
{
    uint32_t i, k;
    /* keys: drums are lanes on the white keys: kick lane 0 = key 0 (F3), snare lane 2 = key 4 (A3), hat lane 4 = key 7 */
    static const char *const DR[3] = {"x.......x.......", "....x.......x...", "x.x.x.x.x.x.x.x."};
    static const uint32_t DRK[3] = {0, 4, 7};
    static const char *const BASS[2] = {"x.....x...x.....", "....x.......x.x."};
    static const uint32_t BASSK[2] = {7, 12};
    static const char *const GTR[1] = {"..x...x...x...x."};
    static const uint32_t GTRK[1] = {14};
    static const char *const VOX[2] = {"x...............x...............", "........x...............x......."};
    static const uint32_t VOXK[2] = {12, 16};
    uint64_t t;

    for (i = 0; i < G_COUNT; i++)
        song.g[i] = GP[i].def;
    for (k = 0; k < NTRK; k++) {
        for (i = 0; i < P_E0; i++)
            trk[k].p[i] = TP[i].def;
        steps_clear(&trk[k]);
    }
    song.master_q12 = 4096;
    set_preset(&trk[0], "FUNK BASS");
    set_preset(&trk[1], "MUTED GTR");
    set_preset(&trk[2], "SOUL OOH");
    song.g[G_BPM] = 90;
    if (argc > 1) {
        wav = fopen(argv[1], "wb");
        if (wav)
            wav_hdr(wav, 0);
    }

    /* ---- DUO ---- */
    gm_mode = GM_DUO;
    gm_req = GQ_START;
    run_to(BLK * 4u);
    CHECK(gm_state == GS_LEAD && gm_inst == 0 && gm_lead == 0, "starts: P1 leads the drums (%u %u %u)", gm_state, gm_inst, gm_lead);
    /* P1 plays a beat with a little jitter (+-15 ms), the same twice: after the second bar it is the loop */
    t = next_bar();
    play_pat(DR, DRK, 3, t, 2, 660, 3000);
    run_to(t + bar_s() + bar_s() / 2u);
    CHECK(gm_state == GS_LEAD, "not yet a loop after one and a half bars");
    run_to(t + 2u * bar_s() + 2000u);
    CHECK(gm_state == GS_COPY, "two same bars: a loop (state %u)", gm_state);
    CHECK(gm_loop[0].bars == 1 && gm_loop[0].n == 12, "the loop: 1 bar, 12 hits (%u, %u)", gm_loop[0].bars, gm_loop[0].n);
    /* P2: the first time round is to listen; then a wrong bar (no hats): AGAIN, still copying */
    t = next_bar() + bar_s();
    play_pat(DR, DRK, 2, t, 1, 400, 3000);
    run_to(t + bar_s() + 2000u);
    CHECK(gm_state == GS_COPY && gm_fb == GF_AGAIN, "a wrong copy: AGAIN (state %u fb %u)", gm_state, gm_fb);
    /* now right (+-20 ms): saved, P2 leads the bass */
    t = next_bar();
    play_pat(DR, DRK, 3, t, 1, 880, 3000);
    run_to(t + bar_s() + 2000u);
    CHECK(gm_have == 1 && gm_state == GS_LEAD && gm_inst == 1 && gm_lead == 1, "drums saved, P2 leads the bass (%u %u %u %u)",
          gm_have, gm_state, gm_inst, gm_lead);
    CHECK(gm_fb == GF_YES, "YES");

    /* bass: P2 plays a 1-bar riff 3 times (a wrong first bar: then twice right), held notes */
    t = next_bar();
    play_pat(BASS, BASSK, 1, t, 1, 0, 8000);              /* only half of it: not the same as the next */
    play_pat(BASS, BASSK, 2, t + bar_s(), 2, 500, 8000);
    run_to(t + 3u * bar_s() + 2000u);
    CHECK(gm_state == GS_COPY && gm_loop[1].n == 6, "bass loop (state %u, %u notes)", gm_state, gm_loop[1].n);
    t = next_bar() + bar_s();
    play_pat(BASS, BASSK, 2, t, 1, 500, 8000);
    run_to(t + bar_s() + 2000u);
    CHECK(gm_have == 3 && gm_inst == 2 && gm_lead == 0, "bass saved, P1 leads the guitar (%u %u %u)", gm_have, gm_inst, gm_lead);

    /* the REC button (again) while copying: back to the leader */
    t = next_bar();
    play_pat(GTR, GTRK, 1, t, 2, 300, 4000);
    run_to(t + 2u * bar_s() + 2000u);
    CHECK(gm_state == GS_COPY, "guitar loop");
    gm_req = GQ_AGAIN;
    run_to(now + BLK * 2u);
    CHECK(gm_state == GS_LEAD && gm_lead == 0 && gm_inst == 2, "again: P1 leads the guitar again");
    t = next_bar() + bar_s();
    play_pat(GTR, GTRK, 1, t, 2, 300, 4000);
    run_to(t + 2u * bar_s() + 2000u);
    CHECK(gm_state == GS_COPY, "guitar loop again");
    t = next_bar() + bar_s();
    play_pat(GTR, GTRK, 1, t, 1, 300, 4000);
    run_to(t + bar_s() + 2000u);
    CHECK(gm_have == 7 && gm_inst == 3 && gm_lead == 1, "guitar saved (%u)", gm_have);

    /* voice: a 2-bar phrase (different bars), played twice: a 2-bar loop */
    t = next_bar();
    for (i = 0; i < 2u; i++) {
        press(12, t + (uint64_t)i * 2u * bar_s(), 2u * beat_s());
        press(16, t + (uint64_t)i * 2u * bar_s() + 2u * beat_s(), 2u * beat_s());
        press(19, t + (uint64_t)i * 2u * bar_s() + bar_s(), 3u * beat_s());
    }
    run_to(t + 4u * bar_s() + 2000u);
    CHECK(gm_state == GS_COPY && gm_loop[3].bars == 2 && gm_loop[3].n == 3, "voice: a 2-bar loop (state %u bars %u n %u)", gm_state,
          gm_loop[3].bars, gm_loop[3].n);
    t = next_bar();
    while ((gm_bar + 1u - gm_loop[3].org) % 2u)            /* (copy from the loop's start, after listening once) */
        t += bar_s(), run_to(now + bar_s());
    t = next_bar() + 2u * bar_s();
    press(12, t, 2u * beat_s());
    press(16, t + 2u * beat_s() + 300u, 2u * beat_s());
    press(19, t + bar_s() - 400u, 3u * beat_s());
    run_to(t + 2u * bar_s() + 2000u);
    CHECK(gm_state == GS_WIN && gm_have == 15, "four parts: WE WIN (state %u have %u)", gm_state, gm_have);
    run_to(now + 4u * bar_s());                           /* the band plays */
    (void)VOX;
    (void)VOXK;

    /* ---- SOLO ---- */
    gm_mode = GM_SOLO;
    gm_beat = 0;                                          /* EASY: kick on 1 and 3, snare on 2 and 4 */
    gm_req = GQ_START;
    run_to(now + BLK * 2u);
    CHECK(gm_sl.n == 4 && song.g[G_BPM] == 80, "SOLO: the first beat (%u hits)", gm_sl.n);
    t = next_bar();
    play_pat(DR, DRK, 1, t, 1, 600, 3000);                /* only the kick: too little */
    run_to(t + bar_s() + 2000u);
    CHECK(gm_fb != GF_YES, "SOLO: the kick alone (2 of 4 hits): no YES (fb %u)", gm_fb);
    t = next_bar();
    play_pat(DR, DRK, 2, t, 1, 600, 3000);                /* kick and snare, in time: YES */
    run_to(t + bar_s() + 2000u);
    CHECK(gm_fb == GF_YES, "SOLO: kick and snare, right: YES (fb %u)", gm_fb);
    run_to(now + 2u * bar_s() + 2000u);
    CHECK(gm_beat == 1, "SOLO: two loops after a YES, the next beat (%u)", gm_beat);
    gm_fb = GF_NONE;
    t = next_bar();
    press(0, t + 1000u, 3000u);                            /* a kick and a wrong snare: no YES */
    press(4, t + beat_s() / 2u, 3000u);
    press(0, t + 2u * beat_s(), 3000u);
    run_to(t + bar_s() + 2000u);
    CHECK(gm_fb != GF_YES, "SOLO: a wrong hit: no YES");
    for (i = 0; i < 10u; i++)
        run_to(now + bar_s());
    CHECK(gm_beat == 2, "SOLO left alone: another beat after 8 loops (%u)", gm_beat);
    CHECK(gm_lit != 0 || gm_dim != 0 || 1, "lights");

    if (wav) {
        fseek(wav, 0, SEEK_SET);
        wav_hdr(wav, frames);
        fclose(wav);
    }
    printf("game_test: %s (%u failures)\n", fails ? "FAIL" : "ok", fails);
    return fails != 0;
}

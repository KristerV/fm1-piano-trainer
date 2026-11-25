/* SPDX-License-Identifier: GPL-3.0-only */
/* BEAT GAME, the screen (game_ui.c includes it; tests/game_screen.c draws it on the host). Two strips of 240 x 120,
 * each redrawn only when what it shows changes: the top says whose turn it is (or the beat), the bottom the band, the
 * feedback and the beat of the bar. */
static uint32_t gm_fb_seen, gm_fb_t;   /* the feedback word shown: which one, since when */
static uint8_t gm_fb_on, gm_msg_on;    /* the feedback word / the sound's name is up */
static uint32_t gm_msg_t;              /* the sound's name shown (PRESETS turned), since when */
static uint8_t gm_force;               /* redraw everything */
static const char *const GM_INST_NAME[GM_NINST] = {"DRUMS", "BASS", "GUITAR", "VOICE"};
static const char *const GM_TOL_NAME[3] = {"EASY", "OK", "HARD"};
/* ------------------------------------------------------------ screen --- */
#define GM_P1 RGB(40, 124, 255)
#define GM_P2 RGB(255, 98, 26)
#define GM_GOLD RGB(255, 206, 40)
#define GM_GREEN RGB(60, 220, 100)
#define GM_GRAY RGB(70, 70, 70)
#define GM_DARK RGB(28, 28, 28)
static uint16_t gm_inst_col(uint32_t i) { return TE_COL_DEF[GM_TRK[i] & 3u]; }
UI_SMALL static void gm_text_c(int32_t y, const felucca_font_t *f, const char *s, uint16_t c)   /* centred */
{
    cv_text((240 - text_w(f, s)) / 2, y, f, s, c);
}
UI_SMALL static void gm_frame(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c, int32_t th)
{
    cv_rect(x, y, w, th, c);
    cv_rect(x, y + h - th, w, th, c);
    cv_rect(x, y, th, h, c);
    cv_rect(x + w - th, y, th, h, c);
}
UI_SMALL static const char *gm_sound_name(void)       /* the sound of what is played now */
{
    uint32_t gi = gm_live_inst();
    const track_t *t = &trk[GM_TRK[gi]];
    if (is_drum(t))
        return DRUM_KIT_NAMES[drum_kit()];
    return t->user ? "MY SOUND" : ENGINES[t->eng_req % NENGINES]->presets[t->preset % ENGINES[t->eng_req % NENGINES]->npresets].name;
}

UI_SMALL static void game_draw(void)
{
    static uint32_t top_sig = 0xFFFFFFFFu, bot_sig = 0xFFFFFFFFu;
    uint32_t mode = gm_mode, st = gm_state, gi = gm_inst, lead = gm_lead, have = gm_have, beat = gm_beatno;
    uint32_t fb = 0, msg = gm_msg_on && fm1_ms - gm_msg_t < 1500u, sig, i;
    char b[24];
    if (gm_fb_n != gm_fb_seen) {
        gm_fb_seen = gm_fb_n;
        gm_fb_t = fm1_ms;
        gm_fb_on = 1;
    }
    if (gm_fb_on && fm1_ms - gm_fb_t < 1600u)
        fb = gm_fb;
    else
        gm_fb_on = 0;
    if (!msg)
        gm_msg_on = 0;
    if (gm_force) {
        top_sig = bot_sig = 0xFFFFFFFFu;
        gm_force = 0;
    }
    /* the top: the mode, the tempo; whose turn (DUO) or the beat (SOLO); the instrument */
    sig = mode | st << 2 | gi << 4 | lead << 6 | (uint32_t)gm_beat << 7 | (uint32_t)gm_tol << 12 |
          (uint32_t)song.g[G_BPM] << 14 | (uint32_t)(gm_oct + 2) << 22;
    if (sig != top_sig) {
        top_sig = sig;
        cv_begin(240, 120, RGB(0, 0, 0));
        cv_text(6, 2, &FONT_S, mode == GM_SOLO ? "SOLO" : "2 PLAYERS", C_GRAY);
        fmt_int(b, song.g[G_BPM]);
        str_cpy(b + str_len(b), " BPM", 8);
        cv_text(234 - text_w(&FONT_S, b), 2, &FONT_S, b, C_GRAY);
        gm_text_c(2, &FONT_S, GM_TOL_NAME[gm_tol % 3u], C_DIM);
        if (mode == GM_SOLO) {
            cv_rect(8, 24, 224, 58, GM_DARK);
            gm_text_c(37, &FONT_L, GM_BEATS[gm_beat % GM_NBEATS].name, GM_GOLD);
            str_cpy(b, "BEAT ", sizeof b);
            fmt_int(b + 5, (int32_t)gm_beat + 1);
            str_cpy(b + str_len(b), " / 16", 8);
            gm_text_c(94, &FONT_S, b, C_GRAY);
        } else if (st == GS_WIN) {
            cv_rect(8, 24, 224, 58, GM_GOLD);
            gm_text_c(37, &FONT_L, "WE WIN!", RGB(0, 0, 0));
            gm_text_c(88, &FONT_L, "THE BAND", GM_GOLD);
        } else {
            uint32_t who = st == GS_LEAD ? lead : lead ^ 1u;
            cv_rect(8, 24, 224, 58, who ? GM_P2 : GM_P1);
            str_cpy(b, who ? "P2 " : "P1 ", sizeof b);
            str_cpy(b + 3, st == GS_LEAD ? "PLAYS" : "COPIES", 10);
            gm_text_c(37, &FONT_L, b, RGB(0, 0, 0));
            str_cpy(b, GM_INST_NAME[gi % GM_NINST], sizeof b);
            if (gm_oct && gi) {
                uint32_t n = str_len(b);
                b[n] = ' ';
                b[n + 1] = gm_oct > 0 ? '+' : '-';
                b[n + 2] = (char)('0' + (gm_oct > 0 ? gm_oct : -gm_oct));
                b[n + 3] = 0;
            }
            gm_text_c(88, &FONT_L, b, gm_inst_col(gi % GM_NINST));
        }
        cv_blit(0, 0);
    }
    /* the bottom: the band (DUO), the feedback, the metronome */
    sig = mode | have << 2 | gi << 6 | st << 8 | fb << 10 | beat << 13 | msg << 15 | (uint32_t)gm_loopbar << 16 |
          (uint32_t)gm_loopbars << 19 | (msg ? (uint32_t)(trk[song.sel % NTRK].preset + trk[TRK_DRUM].p[P_E0] * 7) << 22 : 0u);
    if (sig != bot_sig) {
        bot_sig = sig;
        cv_begin(240, 120, RGB(0, 0, 0));
        if (mode == GM_DUO)
            for (i = 0; i < GM_NINST; i++) {
                int32_t x = 6 + (int32_t)i * 58;
                uint16_t c = gm_inst_col(i);
                if ((have >> i) & 1u) {
                    cv_rect(x, 4, 54, 30, c);
                    cv_text(x + (54 - text_w(&FONT_S, GM_INST_NAME[i])) / 2, 11, &FONT_S, GM_INST_NAME[i], RGB(0, 0, 0));
                } else {
                    gm_frame(x, 4, 54, 30, i == gi && st != GS_WIN ? c : GM_GRAY, i == gi ? 3 : 1);
                    cv_text(x + (54 - text_w(&FONT_S, GM_INST_NAME[i])) / 2, 11, &FONT_S, GM_INST_NAME[i],
                            i == gi ? c : GM_GRAY);
                }
            }
        if (msg) {
            gm_text_c(44, &FONT_S, gm_sound_name(), C_WHITE);
        } else if (fb == GF_YES) {
            gm_text_c(40, &FONT_L, "YES!", GM_GREEN);
        } else if (fb == GF_AGAIN) {
            gm_text_c(40, &FONT_L, "AGAIN", GM_P2);
        } else if (fb == GF_LOOP) {
            gm_text_c(40, &FONT_L, "GOT IT!", GM_GOLD);
        } else if (gm_loopbars > 1u) {                   /* a longer loop: which of its bars */
            for (i = 0; i < gm_loopbars; i++)
                cv_rect(120 - (int32_t)gm_loopbars * 9 + (int32_t)i * 18 + 3, 52, 12, 12, i == gm_loopbar ? C_HI : GM_GRAY);
        }
        for (i = 0; i < 4u; i++) {                       /* the beat: four squares */
            int32_t x = 8 + (int32_t)i * 58;
            if (i == beat)
                cv_rect(x, 80, 50, 36, i ? C_HI : C_WHITE);
            else
                gm_frame(x, 80, 50, 36, GM_GRAY, 2);
        }
        cv_blit(0, 120);
    }
}


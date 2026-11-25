/* SPDX-License-Identifier: GPL-3.0-only */
/* BEAT GAME, the panel side (main loop): taking over and giving back SLOOP, the buttons, the knobs, the lights and
 * the screen. The game itself is game.c (the audio ISR).
 *
 * SEQ: SLOOP -> SOLO -> DUO -> SLOOP. HOME: back to SLOOP. Left alone (SLOOP stopped, or DUO), the SOLO beats start
 * on their own (the screensaver).
 * SELECT tempo, PRESETS the sound of the instrument being played (DUO; the drum kit on the drums and in SOLO),
 * ALGORITHM (SOLO) the beat, KNOB 1 how strict (EASY / OK / HARD). MASTER the volume, as always.
 * PLAY: SOLO the next beat, DUO the leader plays it again. REC: again (and after a win: a new game).
 * OCT- / OCT+ the octave of the bass, guitar and voice (both: back to 0). */

#include "game_draw.c"            /* the screen (on its own: the host test draws it too) */
#define GM_SAVER_MS 180000u            /* SLOOP stopped and left alone this long: the screensaver (SOLO) */
#define GM_DUO_IDLE_MS 90000u          /* DUO left alone this long: SOLO again */
static const char *const GM_SOUND[GM_NINST] = {0, "FUNK BASS", "MUTED GTR", "SOUL OOH"};   /* SLOOP presets */

static struct {                        /* what the game changed, given back to SLOOP when it ends */
    int16_t p[NTRK][P_COUNT];
    uint8_t eng[NTRK], preset[NTRK], user[NTRK];
    int16_t bpm;
    uint8_t sel, solo;
    int8_t octave;
} gm_snap;
static uint32_t gm_idle_t;             /* the last time anyone touched anything (ms) */
static uint8_t gm_eat;                 /* buttons down when the game took over / changed: their release does nothing */

UI_SMALL static int gm_find(const char *name, uint32_t *ei, uint32_t *pi)   /* a factory preset by its name */
{
    uint32_t e, k;
    for (e = 0; e < NENGINES; e++)
        for (k = 0; k < ENGINES[e]->npresets; k++)
            if (str_eq(ENGINES[e]->presets[k].name, name)) {
                *ei = e;
                *pi = k;
                return 1;
            }
    return 0;
}
UI_SMALL static void gm_plain(track_t *t)       /* nothing that would get between the keys and the sound */
{
    t->p[P_AMODE] = 0;
    t->p[P_AHOLD] = 0;
    t->p[P_CHORD] = 0;
    t->p[P_QUANT] = 0;
    t->p[P_TRANS] = 0;
    t->p[P_MUTE] = 0;
}

UI_SMALL static void game_enter(uint32_t mode)
{
    uint32_t i;
    if (!gm_mode) {                                      /* from SLOOP: keep what it had */
        if (song.playing)
            transport_req = 2;
        for (i = 0; i < NTRK; i++) {
            memcpy(gm_snap.p[i], trk[i].p, sizeof gm_snap.p[i]);
            gm_snap.eng[i] = trk[i].eng_req;
            gm_snap.preset[i] = trk[i].preset;
            gm_snap.user[i] = trk[i].user;
        }
        gm_snap.bpm = song.g[G_BPM];
        gm_snap.sel = song.sel;
        gm_snap.solo = song.solo;
        gm_snap.octave = song.octave;
        for (i = 1; i < GM_NINST; i++) {                 /* the band's sounds */
            track_t *t = &trk[GM_TRK[i]];
            uint32_t ei, pi;
            if (gm_find(GM_SOUND[i], &ei, &pi)) {
                if (t->eng_req != ei)
                    set_engine_of(t, ei);
                apply_preset_to(t, pi);
            }
        }
        for (i = 0; i < NTRK; i++)
            gm_plain(&trk[i]);
        song.solo = 0;
        song.octave = 0;
        song.g[G_BPM] = 90;
        panic_req = (uint8_t)((1u << NTRK) - 1u);
        punch.req = -1;
        punch.hold = 0;
        thr_req = 0;
        vis_on = 0;
        led_pos_init();
    }
    fm1_irq_off();
    gm_mode = (uint8_t)mode;
    gm_oct = 0;
    gm_req = GQ_START;
    fm1_irq_on();
    gm_eat = 1;
    gm_force = 1;
    gm_idle_t = fm1_ms;
    gm_fb_seen = gm_fb_n;
}

UI_SMALL static void game_exit(void)
{
    uint32_t i;
    fm1_irq_off();
    gm_mode = GM_OFF;
    gm_all_off();
    kb_prev = fm1_in.notes;                              /* (keys still down: SLOOP waits for them to come up) */
    memset(kb_kind, KS_NONE, sizeof kb_kind);
    fm1_irq_on();
    for (i = 0; i < NTRK; i++) {                         /* SLOOP's sounds back */
        track_t *t = &trk[i];
        if (!is_drum(t) && t->eng_req != gm_snap.eng[i])
            set_engine_of(t, gm_snap.eng[i]);
        fm1_irq_off();
        memcpy(t->p, gm_snap.p[i], sizeof t->p);
        t->preset = gm_snap.preset[i];
        t->user = gm_snap.user[i];
        fm1_irq_on();
        if (!is_drum(t))
            fm6_track_loaded(t);
    }
    song.g[G_BPM] = gm_snap.bpm;
    song.sel = gm_snap.sel;
    song.solo = gm_snap.solo;
    song.octave = gm_snap.octave;
    panic_req = (uint8_t)((1u << NTRK) - 1u);
    sync_reload = 1;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui_input_ms = fm1_ms;
    ui.force = 1;
}

/* the main loop, SLOOP running: the screensaver when it has been left alone */
UI_SMALL static void game_idle_check(void)
{
    if (BEAT_GAME && !gm_mode && !song.playing && !ui.menu && !rec_wait && !ft_on && !ci_on && fm1_in.buttons == 0u &&
        fm1_in.notes == 0u && fm1_ms > GM_SAVER_MS && fm1_ms - ui_input_ms > GM_SAVER_MS)
        game_enter(GM_SOLO);
}

/* ------------------------------------------------------------- input --- */
UI_SMALL static void game_input(void)
{
    uint32_t rel, pr = fm1_input_edges(&rel), notes = fm1_input_note_edges(), k;
    uint32_t bt = 1u << panel.btn[B_SEQ], bh = 1u << panel.btn[B_HOME], bp = 1u << panel.btn[B_PLAY],
             br = 1u << panel.btn[B_REC], bo = 1u << panel.btn[B_OCTDN], bu = 1u << panel.btn[B_OCTUP];
    int32_t s;
    enc_hold = 0;
    if (pr || rel || notes)
        gm_idle_t = fm1_ms;
    if (gm_eat) {                                        /* (the press that brought us here: its release is not ours) */
        if (!(fm1_in.buttons & (bt | bh)))
            gm_eat = 0;
        rel &= ~(bt | bh);
    }
    if (rel & bh) {
        game_exit();
        return;
    }
    if (rel & bt) {
        if (gm_mode == GM_SOLO)
            game_enter(GM_DUO);
        else {
            game_exit();
            return;
        }
    }
    if (pr & bp)
        gm_req = gm_mode == GM_SOLO ? GQ_NEXT : GQ_AGAIN;
    if (pr & br)
        gm_req = GQ_AGAIN;
    if (pr & (bo | bu)) {
        if ((fm1_in.buttons & (bo | bu)) == (bo | bu))
            gm_oct = 0;
        else if (pr & bo)
            gm_oct = (int8_t)(gm_oct > -2 ? gm_oct - 1 : gm_oct);
        else
            gm_oct = (int8_t)(gm_oct < 2 ? gm_oct + 1 : gm_oct);
    }
    if ((s = panel_enc(EN_SELECT)) != 0) {               /* SELECT: the tempo */
        song.g[G_BPM] = (int16_t)clamp(song.g[G_BPM] + accel(EN_SELECT, s, 200), 40, 200);
        gm_idle_t = fm1_ms;
    }
    if ((s = panel_enc(EN_ALGO)) != 0) {                 /* ALGORITHM: SOLO the beat */
        if (gm_mode == GM_SOLO)
            gm_req = s > 0 ? GQ_NEXT : GQ_PREV;
        gm_idle_t = fm1_ms;
    }
    if ((s = panel_enc(EN_PRESET)) != 0) {               /* PRESETS: the sound of what is played */
        uint32_t gi = gm_live_inst();
        track_t *t = &trk[GM_TRK[gi]];
        if (is_drum(t)) {
            t->p[P_E0] = (int16_t)clamp(t->p[P_E0] + s, 0, DRUM_KITS - 1);
        } else {
            uint32_t total, cur;
            song.sel = GM_TRK[gi];
            cur = preset_pos(&total);
            if (total)
                preset_go((uint32_t)(((int32_t)cur + s % (int32_t)total + (int32_t)total) % (int32_t)total));
            gm_plain(t);
        }
        gm_msg_t = fm1_ms;
        gm_msg_on = 1;
        gm_idle_t = fm1_ms;
    }
    if ((s = panel_enc(EN_K1)) != 0) {                   /* KNOB 1: how strict */
        gm_tol = (uint8_t)clamp((int32_t)gm_tol + (s > 0 ? 1 : -1), 0, 2);
        gm_idle_t = fm1_ms;
    }
    for (k = 1; k < 4u; k++)
        panel_enc(EN_K1 + k);
    if (gm_mode == GM_DUO && fm1_ms - gm_idle_t > GM_DUO_IDLE_MS)
        game_enter(GM_SOLO);                             /* nobody plays: the screensaver */
}

/* ------------------------------------------------------------ lights --- */
UI_SMALL static void game_leds(void)
{
    uint8_t nl[FM1_NCOL] = {0}, dl[FM1_NCOL] = {0};
    uint32_t k, c, lit = gm_lit, dim = gm_dim & ~lit, beat_on = gm_u % BEAT_U < BEAT_U / 5u;
    led_put(nl, panel.btn[B_SEQ], gm_mode == GM_SOLO || ((fm1_ms / 400u) & 1u));   /* DUO: SEQ blinks */
    led_put(nl, panel.btn[B_PLAY], (int)beat_on);
    led_put(nl, panel.btn[B_REC], gm_mode == GM_DUO && gm_state == GS_COPY);
    led_put(nl, panel.btn[B_OCTDN], gm_oct < 0);
    led_put(nl, panel.btn[B_OCTUP], gm_oct > 0);
    for (k = 0; k < 27u; k++) {
        led_put(nl, 14u + k, (int)((lit >> k) & 1u));
        led_put(dl, 14u + k, (int)((dim >> k) & 1u));
    }
    for (c = 0; c < FM1_NCOL; c++) {
        fm1_led[c] = nl[c];
        fm1_led_dim[c] = dl[c];
        fm1_led_bg[c] = 0;
    }
}

UI_SMALL static void game_frame(void)
{
    game_input();
    if (!gm_mode)
        return;
    game_leds();
    game_draw();
}

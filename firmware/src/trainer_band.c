/* SPDX-License-Identifier: GPL-3.0-only */
/* Game 3 BAND (trainer.c, the ENV button): a loop of up to four parts (drums, bass, chords, melody), learned one
 * part at a time in WAIT style. The part's next step lights (two keys at once when two sounds play together: kick
 * and hat), the loop waits until every lit key was pressed. A part played REPEAT times is learned: the band plays
 * what is learned so far, twice round (LISTEN), and the next part starts. After the last one the whole band plays,
 * round and round (FINALE), until PLAY. Part i plays on track i+1, the sounds the song's (trainer_bands.h).
 *
 *   KNOB 1 SONG   KNOB 2 PART (where to start: the parts before it count as learned)   KNOB 3 SPEED   KNOB 4 REPEAT
 *
 * Included at the end of trainer.c: its helpers are all here. The keys and the playback run in the audio ISR
 * (tb_down from trn_down, tb_block from trn_block), the rest in the main loop. */

typedef struct {
    const char *name;
    uint8_t drums, engine, preset;
    int8_t oct;                                   /* the sound: the key + 12 * oct (not the drums) */
    uint8_t steps;                                /* the part's loop, sixteenths */
    const uint8_t *ev;                            /* (step, key, length) by step */
    uint16_t nev;
} trn_part_t;
typedef struct { const char *name; uint8_t bpm, nparts; trn_part_t part[4]; } trn_band_t;
#define TRN_PART(name, drums, eng, pre, oct, steps, a) {name, drums, eng, pre, oct, steps, a, sizeof a / 3u}
#include "trainer_bands.h"
#define TRN_NBAND (sizeof TRN_BANDS / sizeof TRN_BANDS[0])

/* SLOOP's sixteen drum sounds, one per white key from F3, and the GM note each plays */
static const uint8_t TB_GM[16] = {36, 35, 38, 39, 42, 46, 44, 37, 40, 43, 48, 49, 51, 70, 63, 56};
static const char *const TB_DRUM[16] = {"KICK", "KICK", "SNARE", "CLAP", "HAT", "OPEN HAT", "PEDAL", "RIM",
                                        "SNARE", "LOW TOM", "HI TOM", "CRASH", "RIDE", "SHAKER", "CONGA", "BELL"};

enum { BS_STOP, BS_LEARN, BS_LISTEN, BS_FINALE };
#define TB_LISTEN_MIN 32u                         /* LISTEN plays at least this long (two bars of 4/4) */

static struct {
    uint8_t band, part, rep;                      /* the main loop's: the song, the part to start from, passes a part */
    volatile uint8_t state, cur, pass, learned;   /* the ISR's: what happens, the part (learning or last), its pass */
    volatile uint8_t got;                         /* LEARN: the group's events pressed (bit per event) */
    volatile uint16_t i, r;                       /* LEARN: the group's first event, the part's round in the pass */
    volatile uint32_t lit;                        /* LISTEN / FINALE: the keys the current part sounds */
    int32_t pos;                                  /* LISTEN / FINALE: the clock, sixteenths Q16 */
    uint32_t acc, step;                           /* .. its remainder, the next step to play */
    struct { uint8_t trk, note, key; uint32_t end; } off[24];
    uint8_t noff;
} tb;

static const trn_band_t *tb_cur(void) { return &TRN_BANDS[tb.band % TRN_NBAND]; }
static const trn_part_t *tb_part(uint32_t i) { return &tb_cur()->part[i % 4u]; }
static uint32_t tb_len(void)                       /* the band's loop: its longest part */
{
    const trn_band_t *b = tb_cur();
    uint32_t i, n = 16;
    for (i = 0; i < b->nparts; i++)
        if (b->part[i].steps > n)
            n = b->part[i].steps;
    return n;
}
/* LEARN: one pass is the part's own loop (REPEAT passes); the band's loop only sets how long LISTEN plays */
static uint32_t tb_rounds(const trn_part_t *p) { (void)p; return 1u; }

/* the drum lane of key k (0..26): its white key, a black key the white one left of it */
static uint32_t tb_lane(uint32_t k)
{
    uint32_t i = 15;
    while (i && TRN_WHITE[i] > k)
        i--;
    return i;
}
/* the key a press counts as (drums: its white key), the note it sounds */
static uint32_t tb_key(const trn_part_t *p, uint32_t k) { return TRN_KEY0 + (p->drums ? TRN_WHITE[tb_lane(k)] : k); }
static uint32_t tb_sound(const trn_part_t *p, uint32_t key)
{
    return p->drums ? TB_GM[tb_lane(key - TRN_KEY0)] : (uint32_t)((int32_t)key + 12 * p->oct);
}

/* LEARN: the current group, events i .. *end of the part (one step) */
static uint32_t tb_group_end(const trn_part_t *p, uint32_t i)
{
    uint32_t j = i;
    while (j < p->nev && p->ev[3u * j] == p->ev[3u * i] && j - i < 8u)
        j++;
    return j;
}

/* ------------------------------------------------------- playback --- */
static void tb_flush(void)
{
    uint32_t k;
    for (k = 0; k < tb.noff; k++)
        trn_off_note(&trk[tb.off[k].trk], tb.off[k].note);
    tb.noff = 0;
    tb.lit = 0;
}

static void tb_stop(void)
{
    tb_flush();
    tb.state = BS_STOP;
}

static void tb_play_from(uint32_t state)
{
    tb_flush();
    tb.state = (uint8_t)state;
    tb.pos = 0;
    tb.acc = 0;
    tb.step = 0;
}

/* PLAY: learn from the PART knob's part, the parts before it count as learned */
static void tb_start(void)
{
    tb_flush();
    tb.cur = (uint8_t)(tb.part % (tb_cur()->nparts ? tb_cur()->nparts : 1u));
    tb.learned = (uint8_t)((1u << tb.cur) - 1u);
    tb.pass = 0;
    tb.i = tb.r = 0;
    tb.got = 0;
    tb.state = BS_LEARN;
    trn.fb = FB_NONE;
}

/* a part learned: the band so far, then the next part, or the whole band */
static void tb_part_done(void)
{
    const trn_band_t *b = tb_cur();
    uint32_t q;
    tb.learned |= (uint8_t)(1u << tb.cur);
    for (q = 0; q < b->nparts && ((tb.learned >> q) & 1u); q++)
        ;
    tb_play_from(q < b->nparts ? BS_LISTEN : BS_FINALE);
}

/* step s of the playback: what ends, then what starts */
static void tb_play_step(uint32_t s)
{
    const trn_band_t *b = tb_cur();
    uint32_t k, q, j;
    for (k = 0; k < tb.noff;) {
        if (tb.off[k].end <= s) {
            trn_off_note(&trk[tb.off[k].trk], tb.off[k].note);
            if (tb.off[k].trk == tb.cur)
                tb.lit &= ~(1u << (tb.off[k].key - TRN_KEY0));
            tb.off[k] = tb.off[--tb.noff];
        } else {
            k++;
        }
    }
    for (q = 0; q < b->nparts; q++) {
        const trn_part_t *p = &b->part[q];
        uint32_t at = s % (p->steps ? p->steps : 16u);
        if (tb.state == BS_LISTEN && !((tb.learned >> q) & 1u))
            continue;
        for (j = 0; j < p->nev; j++) {
            uint32_t key = p->ev[3u * j + 1u], note;
            if (p->ev[3u * j] != at)
                continue;
            note = tb_sound(p, key);
            trn_on_note(&trk[q], note);
            if (q == tb.cur)
                tb.lit |= 1u << (key - TRN_KEY0);
            if (tb.noff < sizeof tb.off / sizeof tb.off[0]) {
                tb.off[tb.noff].trk = (uint8_t)q;
                tb.off[tb.noff].note = (uint8_t)note;
                tb.off[tb.noff].key = (uint8_t)key;
                tb.off[tb.noff].end = s + (p->ev[3u * j + 2u] ? p->ev[3u * j + 2u] : 1u);
                tb.noff++;
            }
        }
    }
}

/* LISTEN: the longest part learned so far, once round (at least TB_LISTEN_MIN) */
static uint32_t tb_listen_len(void)
{
    const trn_band_t *b = tb_cur();
    uint32_t q, n = TB_LISTEN_MIN;
    for (q = 0; q < b->nparts; q++)
        if (((tb.learned >> q) & 1u) && b->part[q].steps > n)
            n = b->part[q].steps;
    return n;
}

/* the audio ISR, every block */
static void tb_block(uint32_t n)
{
    int32_t q;
    if (tb.state != BS_LISTEN && tb.state != BS_FINALE)
        return;
    tb.acc += n * (uint32_t)trn.speed[TG_BAND] * 65536u;
    q = (int32_t)(tb.acc / (FS * 15u));
    tb.acc -= (uint32_t)q * (FS * 15u);
    tb.pos += q;
    while (tb.step <= (uint32_t)(tb.pos >> 16)) {
        if (tb.state == BS_LISTEN && tb.step >= tb_listen_len()) {   /* heard: the next part */
            const trn_band_t *b = tb_cur();
            uint32_t p;
            tb_flush();
            for (p = 0; p < b->nparts && ((tb.learned >> p) & 1u); p++)
                ;
            tb.cur = (uint8_t)p;
            tb.pass = 0;
            tb.i = tb.r = 0;
            tb.got = 0;
            tb.state = BS_LEARN;
            return;
        }
        tb_play_step(tb.step++);
    }
}

/* ------------------------------------------------------------- keys --- */
static void tb_next_group(void)
{
    const trn_part_t *p = tb_part(tb.cur);
    uint32_t j = tb_group_end(p, tb.i);
    tb.got = 0;
    if (j < p->nev) {
        tb.i = (uint16_t)j;
        return;
    }
    tb.i = 0;
    if (++tb.r < tb_rounds(p))
        return;
    tb.r = 0;
    if (++tb.pass < (tb.rep ? tb.rep : 1u))
        return;
    tb_part_done();
}

/* a key down in BAND (the ISR): it plays the current part's sound; LEARN: does it play a lit key? */
static void tb_down(uint32_t k)
{
    const trn_part_t *p = tb_part(tb.cur);
    uint32_t key = tb_key(p, k), note = tb_sound(p, key), e, j, hit = 0;
    trn.kn[k][0] = (uint8_t)note;
    trn.kc[k] = 1;
    trn.ktrk[k] = tb.cur;
    trn_on_note(&trk[tb.cur], note);
    if (tb.state == BS_LEARN && p->nev) {
        e = tb_group_end(p, tb.i);
        for (j = tb.i; j < e; j++)
            if (p->ev[3u * j + 1u] == key && !((tb.got >> (j - tb.i)) & 1u)) {
                tb.got |= (uint8_t)(1u << (j - tb.i));
                hit = 1;
                break;
            }
        if (!hit) {
            for (j = tb.i; j < e && p->ev[3u * j + 1u] != key; j++)
                ;
            if (j == e)                              /* (a lit key pressed twice: nothing) */
                trn_feedback(FB_TRY);
        } else if (tb.got == (uint8_t)((1u << (e - tb.i)) - 1u)) {
            trn_feedback(FB_YES);
            tb_next_group();
        }
    }
    trn_sounding();
}

/* the keys to press now (bit k), those of the group pressed already in *done */
static uint32_t tb_targets(uint32_t *done)
{
    const trn_part_t *p = tb_part(tb.state == BS_STOP ? tb.part : tb.cur);
    uint32_t i = tb.state == BS_STOP ? 0u : tb.i, e, j, m = 0, d = 0;
    *done = 0;
    if ((tb.state != BS_LEARN && tb.state != BS_STOP) || !p->nev)
        return 0;
    e = tb_group_end(p, i);
    for (j = i; j < e; j++) {
        uint32_t b = 1u << (p->ev[3u * j + 1u] - TRN_KEY0);
        if (tb.state == BS_LEARN && ((tb.got >> (j - i)) & 1u))
            d |= b;
        else
            m |= b;
    }
    *done = d;
    return m;
}

/* ------------------------------------------------------- main loop --- */
static void tb_load(void)
{
    const trn_band_t *b = tb_cur();
    uint32_t i;
    if (tb_loaded == tb.band + 1u)
        return;
    for (i = 0; i < b->nparts; i++) {
        const trn_part_t *p = &b->part[i];
        track_t *t = &trk[i];
        set_engine_of(t, p->engine);
        apply_preset_to(t, p->preset);
        if (!p->drums)
            t->p[P_VOICE] = V_POLY;
        t->p[P_AMODE] = 0;
    }
    trn.loaded[0] = trn.loaded[1] = 0;               /* (games 1 and 2 load theirs again) */
    tb_loaded = (uint8_t)(tb.band + 1u);
}

static void tb_input(const int32_t *s)
{
    const trn_band_t *b = tb_cur();
    if (s[0]) {
        tb.band = (uint8_t)trn_wrap(tb.band, s[0], TRN_NBAND);
        tb.part = 0;
        trn.speed[TG_BAND] = tb_cur()->bpm;
        trn_reset_sound();
        tb_load();
    }
    if (s[1]) {
        tb.part = (uint8_t)trn_clamp(tb.part + s[1], 0, (b->nparts ? b->nparts : 1) - 1);
        trn_reset_sound();
    }
    if (s[2])
        trn.speed[TG_BAND] = (uint16_t)trn_clamp(trn.speed[TG_BAND] + trn_fast(s[2]), 40, 200);
    if (s[3])
        tb.rep = (uint8_t)trn_clamp(tb.rep + s[3], 1, 4);
}

static void tb_play_button(void)
{
    if (tb.state == BS_STOP)
        trn.req_start = 1;
    else
        trn.req_stop = 1;
}

/* LEARN: the keys of the step after the current one (bit k), 0 at the part's very end */
static uint32_t tb_next_keys(void)
{
    const trn_part_t *p = tb_part(tb.cur);
    uint32_t j, e, m = 0;
    if (tb.state != BS_LEARN || !p->nev)
        return 0;
    j = tb_group_end(p, tb.i);
    if (j >= p->nev) {                              /* round again, or the part is done */
        if (tb.r + 1u >= tb_rounds(p) && tb.pass + 1u >= (tb.rep ? tb.rep : 1u))
            return 0;
        j = 0;
    }
    for (e = tb_group_end(p, j); j < e; j++)
        m |= 1u << (p->ev[3u * j + 1u] - TRN_KEY0);
    return m;
}

static void tb_leds(uint8_t *nl, uint8_t *nd, uint8_t *nb)
{
    uint32_t done, m, k, nx = TRN_SHOW_NEXT ? tb_next_keys() : 0u;
    int hint = trn.fb == FB_TRY && fm1_ms - trn.fb_ms < 1500u;
    m = tb.state == BS_LISTEN || tb.state == BS_FINALE ? tb.lit : tb_targets(&done);
    for (k = 0; k < TRN_NKEY; k++) {
        if ((m >> k) & 1u)
            trn_put(hint && tb.state == BS_LEARN ? nb : nl, 14u + k);   /* after a wrong key: the lit ones breathe */
        else if ((nx >> k) & 1u)
            trn_put(nd, 14u + k);                    /* the next step: the faint glow */
    }
    trn_put(tb.state == BS_STOP ? nb : nl, panel.btn[B_PLAY]);
}

/* what to play, in words: KICK + HAT, or the notes' names */
static void tb_words(char *d, uint32_t n, uint32_t keys)
{
    const trn_part_t *p = tb_part(tb.state == BS_STOP ? tb.part : tb.cur);
    uint32_t k, used = 0;
    char *e = d + n - 1;
    *d = 0;
    for (k = 0; k < TRN_NKEY; k++) {
        const char *w;
        if (!((keys >> k) & 1u))
            continue;
        w = p->drums ? TB_DRUM[tb_lane(k)] : TRN_NN[(TRN_KEY0 + k) % 12u];
        if (used++ && d + 3 < e) {
            *d++ = ' '; *d++ = '+'; *d++ = ' ';
        }
        while (*w && d < e)
            *d++ = *w++;
        *d = 0;
    }
}

static void tb_draw_top(int msg)
{
    const trn_band_t *b = tb_cur();
    uint32_t done, keys = tb_targets(&done), i, h;
    int fbon = trn.fb && fm1_ms - trn.fb_ms < 800u;
    char w[40];
    h = trn_hash(trn_hash(trn_hash(0xBA4Du, tb.band), tb.state), tb.cur | (uint32_t)tb.learned << 8);
    h = trn_hash(trn_hash(trn_hash(h, keys), fbon ? trn.fb : 0u), (uint32_t)msg | (uint32_t)tb.part << 4);
    if (!trn.force && h == trn.sig[0])
        return;
    trn.sig[0] = h;
    cv_begin(240, 120, T_BG);
    cv_rrect(6, 4, 26, 22, 6, TRN_SQ[1], T_BG);
    cv_text_in(6, 4 + CAP_IN(M, 22), 26, &AF_M, "3", TRN_INK, TRN_SQ[1]);
    cv_text(40, 4 + CAP_IN(M, 22), &AF_M, "BAND", T_TEXT);
    if (fbon)
        cv_text_r(234, 4 + CAP_IN(S, 22), &AF_S, TRN_FB[trn.fb % 6u], TRN_FB_C[trn.fb % 6u], T_BG);
    cv_rect(0, 31, 240, 1, T_LINE);
    cv_text_in(0, 36, 240, &AF_M, b->name, T_TEXT, T_BG);
    {   /* the parts: green learned, yellow now, grey to come */
        int32_t n = b->nparts ? b->nparts : 1, gap = 4, wid = (232 - gap * (n - 1)) / n, x = 4;
        for (i = 0; i < b->nparts; i++, x += wid + gap) {
            uint32_t now = tb.state == BS_STOP ? i == tb.part : i == tb.cur && tb.state == BS_LEARN;
            uint16_t c = (tb.learned >> i) & 1u && tb.state != BS_STOP ? TRN_GO : now ? TRN_SQ[1] : TRN_SQ_OFF;
            cv_rrect(x, 58, wid, 18, 5, c, T_BG);
            cv_text_in(x, 58 + CAP_IN(S, 18), wid, &AF_S, b->part[i].name, TRN_INK, c);
        }
    }
    if (tb.state == BS_STOP) {
        cv_text_in(0, 80, 240, &AF_L, "PLAY", TRN_GO, T_BG);
    } else if (tb.state == BS_LISTEN) {
        cv_text_in(0, 84, 240, &AF_M, "LISTEN TO YOUR BAND!", TRN_SQ[1], T_BG);
    } else if (tb.state == BS_FINALE) {
        cv_text_in(0, 80, 240, &AF_L, "YAY", TRN_SQ[1], T_BG);
    } else {
        tb_words(w, sizeof w, keys | done);
        cv_text_in(0, 80, 240, trn_face(w, 236), w, TRN_GO, T_BG);
    }
    if (msg)
        cv_text_in(0, 104, 240, &AF_S, trn.msg, T_MID, T_BG);
    cv_blit(0, 0);
}

static void tb_draw_keys(void)
{
    uint16_t col[TRN_NKEY];
    uint32_t done, keys = tb_targets(&done), lit = tb.lit, notes = fm1_in.notes, k, h, bar = 0;
    if (tb.state == BS_LEARN) {
        const trn_part_t *p = tb_part(tb.cur);
        uint32_t all = (uint32_t)p->nev * tb_rounds(p), at = (uint32_t)tb.r * p->nev + tb.i;
        bar = all ? at * 16u / all : 0u;
    } else if (tb.state == BS_LISTEN || tb.state == BS_FINALE) {
        bar = (tb.step % tb_len()) * 16u / tb_len();
    }
    for (k = 0; k < TRN_NKEY; k++) {
        uint32_t blk = trn_black(k), b = 1u << k;
        col[k] = (keys | lit) & b ? TRN_GO : (done | notes) & b ? TRN_HELD : blk ? TRN_B_KEY : TRN_W_KEY;
    }
    h = trn_hash(trn_hash(trn_hash(keys | lit, done | notes), bar), 0xBA4Du);
    if (!trn.force && h == trn.sig[1])
        return;
    trn.sig[1] = h;
    cv_begin(240, 48, T_BG);
    trn_keyboard(2, 36, col);
    cv_rrect(8, 42, 224, 5, 2, T_RAISE, T_BG);
    if (bar)
        cv_rrect(8, 42, (int32_t)(224u * bar / 16u), 5, 2, TRN_SQ[1], T_BG);
    cv_blit(0, 120);
}

static void tb_draw_squares(void)
{
    const trn_band_t *b = tb_cur();
    char sg[8], of[8] = "OF ", pn[8] = "", sp[8], rp[4] = "1X";
    uint32_t h = trn_hash(trn_hash(trn_hash(0xBA4Du, tb.band), tb.part), trn.speed[TG_BAND] | (uint32_t)tb.rep << 16);
    if (!trn.force && h == trn.sig[2])
        return;
    trn.sig[2] = h;
    trn_itoa(sg, tb.band + 1u);
    trn_itoa(of + 3, TRN_NBAND);
    {
        char *p = trn_itoa(pn, tb.part + 1u);
        *p++ = '/';
        trn_itoa(p, b->nparts);
    }
    trn_itoa(sp, trn.speed[TG_BAND]);
    rp[0] = (char)('0' + (tb.rep ? tb.rep : 1u));
    cv_begin(240, 72, T_BG);
    trn_square(0, "SONG", sg, of, 1);
    trn_square(1, "PART", b->part[tb.part % 4u].name, pn, 1);
    trn_square(2, "SPEED", sp, "BPM", 1);
    trn_square(3, "REPEAT", rp, "TIMES", 1);
    cv_blit(0, 168);
}

static void tb_init(void)
{
    memset(&tb, 0, sizeof tb);
    tb.rep = 2;
    trn.speed[TG_BAND] = TRN_BANDS[0].bpm;
}

/* SPDX-License-Identifier: GPL-3.0-only */
/* Game 3 BAND (trainer.c, the ENV button): a loop of up to four parts (drums, bass, chords, melody), learned one
 * part at a time. Part i plays on track i+1, its sound the song's (trainer_bands.h) or ALGORITHM's.
 *
 *   SEQ   WAIT   (the default, at once) the part's next step lights (two keys when two sounds play together: kick and
 *                hat), the loop waits until every lit key was pressed. Played REPEAT times, the part is learned: the band
 *                plays what is learned so far (LISTEN), and the next part starts. After the last one the whole band
 *                plays, round and round (FINALE).
 *   REC   BEAT   the same with the clock running: the band plays the parts learned, a click keeps the time, the next
 *                step lights at once and is to be played on its beat. What you play is recorded: from then on the band
 *                plays your part as you played it, your timing (to the sixteenth).
 *   PLAY  WATCH  the whole band plays the song, round and round.
 *
 *   KNOB 1 SONG   KNOB 2 PART (where to start: the parts before it count as learned)   KNOB 3 REPEAT
 *
 * Included at the end of trainer.c: its helpers are all here. The keys and the playback run in the audio ISR
 * (tb_down / tb_up from trn_down / trn_up, tb_block from trn_block), the rest in the main loop. */

typedef struct {
    const char *name;
    uint8_t drums, engine, preset;
    int8_t oct;                                   /* the sound: the key + 12 * oct (not the drums) */
    uint8_t steps;                                /* the part's loop, sixteenths */
    const uint8_t *ev;                            /* (step, key, length) by step */
    uint16_t nev;
} trn_part_t;
typedef struct { const char *name; uint8_t bpm, nparts; trn_part_t part[4]; uint8_t beats; } trn_band_t;   /* beats: a bar's
                                                                                                         * (0: 4) */
#define TRN_PART(name, drums, eng, pre, oct, steps, a) {name, drums, eng, pre, oct, steps, a, sizeof a / 3u}
#include "trainer_bands.h"
#define TRN_NBAND (sizeof TRN_BANDS / sizeof TRN_BANDS[0])

/* SLOOP's sixteen drum sounds, one per white key from F3, and the GM note each plays */
static const uint8_t TB_GM[16] = {36, 35, 38, 39, 42, 46, 44, 37, 40, 43, 48, 49, 51, 70, 63, 56};
static const char *const TB_DRUM[16] = {"KICK", "KICK", "SNARE", "CLAP", "HAT", "OPEN HAT", "PEDAL", "RIM",
                                        "SNARE", "LOW TOM", "HI TOM", "CRASH", "RIDE", "SHAKER", "CONGA", "BELL"};
static const char *const TB_KIT[4] = {"DRUMS", "DEEP", "TIGHT", "PERC"};     /* Felucca's DRUM kits */

enum { BS_STOP, BS_LEARN, BS_LISTEN, BS_FINALE, BS_WATCH, BS_BEAT };
#define TB_LISTEN_MIN 32u                         /* LISTEN plays at least this long (two bars of 4/4) */
#define TB_REC 64u                                /* BEAT: the notes of a part recorded */

static struct {
    uint8_t band, part, rep;                      /* the main loop's: the song, the part to start from, passes a part */
    uint8_t snd[4];                               /* ALGORITHM: a part's sound (0: the song's; TRN_INST + 1, a kit + 1) */
    volatile uint8_t mode, state, cur, pass;      /* the ISR's: the way, what happens, the part, its pass */
    volatile uint8_t learned, recd;               /* parts learned, parts recorded (BEAT: the band plays those) */
    volatile uint8_t got;                         /* the group's events pressed (bit per event) */
    volatile uint16_t i, misses;                  /* the group's first event */
    volatile uint32_t lit;                        /* playing: the keys the current part sounds */
    volatile int32_t pos;                         /* the clock, sixteenths Q16 (< 0: BEAT's count-in) */
    uint32_t acc;
    int32_t step;                                 /* the next step to play */
    struct { uint8_t trk, note, key; uint32_t end; } off[24];
    uint8_t noff;
    int32_t rec_pass;                             /* BEAT: the pass being recorded */
    uint8_t rec[4][TB_REC][3], recn[4];           /* .. what was played, as the parts' events */
    uint8_t ropen[TRN_NKEY];                      /* .. a key's note still held (+ 1) */
    int32_t rstart[TRN_NKEY];                     /* .. and its step */
} tb;

static const trn_band_t *tb_cur(void) { return &TRN_BANDS[tb.band % TRN_NBAND]; }
static const trn_part_t *tb_part(uint32_t i) { return &tb_cur()->part[i % 4u]; }
static uint32_t tb_nparts(void) { return tb_cur()->nparts ? tb_cur()->nparts : 1u; }
static uint32_t tb_beats(void) { return tb_cur()->beats ? tb_cur()->beats : 4u; }
static uint32_t tb_steps(const trn_part_t *p) { return p->steps ? p->steps : 16u; }
static uint32_t tb_len(void)                       /* the band's loop: its longest part */
{
    const trn_band_t *b = tb_cur();
    uint32_t i, n = 16;
    for (i = 0; i < b->nparts; i++)
        if (b->part[i].steps > n)
            n = b->part[i].steps;
    return n;
}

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

/* the current group: events i .. end of the part (one step) */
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

static void tb_clock(int32_t from)
{
    tb.pos = from;
    tb.acc = 0;
    tb.step = from < 0 ? 0 : from >> 16;
}

/* BEAT: part cur from its top, after a bar's count-in */
static void tb_beat_part(void)
{
    uint32_t k;
    tb_flush();
    tb.state = BS_BEAT;
    tb.pass = 0;
    tb.i = 0;
    tb.got = 0;
    tb.recn[tb.cur] = 0;
    tb.recd &= (uint8_t)~(1u << tb.cur);
    tb.rec_pass = -1;
    for (k = 0; k < TRN_NKEY; k++)
        tb.ropen[k] = 0;
    tb_clock(-(int32_t)((tb_beats() * 4u) << 16));
    click_req = 2;
}

/* a way from the PART knob's part (the parts before it count as learned) */
static void tb_start(uint32_t mode)
{
    tb_flush();
    tb.mode = (uint8_t)mode;
    tb.cur = (uint8_t)(tb.part % tb_nparts());
    tb.learned = (uint8_t)((1u << tb.cur) - 1u);
    tb.recd = 0;
    tb.pass = 0;
    tb.i = 0;
    tb.got = 0;
    tb.misses = 0;
    trn.fb = FB_NONE;
    if (mode == TM_WATCH) {
        tb.state = BS_WATCH;
        tb_clock(0);
    } else if (mode == TM_BEAT) {
        tb_beat_part();
    } else {
        tb.state = BS_LEARN;
    }
}

/* a part learned: the band so far, then the next part, or the whole band */
static void tb_part_done(void)
{
    const trn_band_t *b = tb_cur();
    uint32_t q;
    tb.learned |= (uint8_t)(1u << tb.cur);
    if (tb.mode == TM_BEAT && tb.recn[tb.cur])
        tb.recd |= (uint8_t)(1u << tb.cur);
    for (q = 0; q < b->nparts && ((tb.learned >> q) & 1u); q++)
        ;
    tb_flush();
    tb.state = q < b->nparts ? BS_LISTEN : BS_FINALE;
    tb_clock(0);
}

/* the next part after LISTEN */
static void tb_next_part(void)
{
    const trn_band_t *b = tb_cur();
    uint32_t p;
    for (p = 0; p < b->nparts && ((tb.learned >> p) & 1u); p++)
        ;
    tb.cur = (uint8_t)p;
    if (tb.mode == TM_BEAT) {
        tb_beat_part();
        return;
    }
    tb_flush();
    tb.pass = 0;
    tb.i = 0;
    tb.got = 0;
    tb.state = BS_LEARN;
}

/* step s of the playback: what ends, then what starts (BEAT's recorded parts as they were played) */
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
        uint32_t at = s % tb_steps(p), nev = p->nev;
        const uint8_t *ev = p->ev;
        if ((tb.state == BS_LISTEN || tb.state == BS_BEAT) && !((tb.learned >> q) & 1u))
            continue;                                /* (LISTEN, BEAT: the parts learned only) */
        if (tb.mode == TM_BEAT && ((tb.recd >> q) & 1u)) {
            ev = tb.rec[q][0];
            nev = tb.recn[q];
        }
        for (j = 0; j < nev; j++) {
            uint32_t key = ev[3u * j + 1u], note;
            if (ev[3u * j] != at)
                continue;
            note = tb_sound(p, key);
            trn_on_note(&trk[q], note);
            if (q == tb.cur)
                tb.lit |= 1u << (key - TRN_KEY0);
            if (tb.noff < sizeof tb.off / sizeof tb.off[0]) {
                tb.off[tb.noff].trk = (uint8_t)q;
                tb.off[tb.noff].note = (uint8_t)note;
                tb.off[tb.noff].key = (uint8_t)key;
                tb.off[tb.noff].end = s + (ev[3u * j + 2u] ? ev[3u * j + 2u] : 1u);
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

/* the group's moment in BEAT (Q16 sixteenths), how far from it a key still counts (~150 ms, at most half a step) */
static int32_t tb_group_t(void) { const trn_part_t *p = tb_part(tb.cur); return (int32_t)((tb.pass * tb_steps(p) + p->ev[3u * tb.i]) << 16); }
static int32_t tb_window(void) { int32_t w = (int32_t)trn.speed[TG_BAND] * 655; return w < 0x8000 ? w : 0x8000; }

/* the group done (played or missed): the next one; a pass done; the part done */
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
    if (++tb.pass < (tb.rep ? tb.rep : 1u))
        return;
    tb_part_done();
}

/* the audio ISR, every block */
static void tb_block(uint32_t n)
{
    int32_t q, old;
    if (tb.state != BS_LISTEN && tb.state != BS_FINALE && tb.state != BS_WATCH && tb.state != BS_BEAT)
        return;
    old = tb.pos;
    tb.acc += n * (uint32_t)trn.speed[TG_BAND] * 65536u;
    q = (int32_t)(tb.acc / (FS * 15u));
    tb.acc -= (uint32_t)q * (FS * 15u);
    tb.pos += q;
    if (tb.state == BS_BEAT) {                       /* the click, each quarter (bar 1 accented) */
        int32_t base = -(int32_t)((64u * tb_beats()) << 18), bo = (old - base) >> 18, bn = (tb.pos - base) >> 18;
        if (bn != bo)
            click_req = (uint32_t)bn % tb_beats() ? 1u : 2u;
    }
    while (tb.pos >= 0 && tb.step <= (tb.pos >> 16)) {
        if (tb.state == BS_LISTEN && (uint32_t)tb.step >= tb_listen_len()) {   /* heard: the next part */
            tb_next_part();
            return;
        }
        tb_play_step((uint32_t)tb.step++);
    }
    if (tb.state == BS_BEAT && tb_part(tb.cur)->nev) {   /* a step not played by the end of its window is missed */
        const trn_part_t *p = tb_part(tb.cur);
        while (tb.state == BS_BEAT && tb.pos > tb_group_t() + tb_window()) {
            tb.misses++;
            trn_feedback(FB_MISS);
            tb_next_group();
        }
        (void)p;
    }
}

/* ------------------------------------------------------------- keys --- */
/* BEAT: a key into the recording of part cur, as a step of its loop (the pass being played) */
static void tb_rec_down(uint32_t k, uint32_t key)
{
    const trn_part_t *p = tb_part(tb.cur);
    int32_t s16 = (tb.pos + 0x8000) >> 16, rp;
    uint32_t st = tb_steps(p);
    if (s16 < 0)
        s16 = 0;
    rp = s16 / (int32_t)st;
    if (rp != tb.rec_pass) {                         /* a new pass: its own recording (the last one counts) */
        tb.rec_pass = rp;
        tb.recn[tb.cur] = 0;
    }
    if (tb.recn[tb.cur] >= TB_REC)
        return;
    tb.rec[tb.cur][tb.recn[tb.cur]][0] = (uint8_t)((uint32_t)s16 % st);
    tb.rec[tb.cur][tb.recn[tb.cur]][1] = (uint8_t)key;
    tb.rec[tb.cur][tb.recn[tb.cur]][2] = 1;
    tb.ropen[k] = (uint8_t)(tb.recn[tb.cur] + 1u);
    tb.rstart[k] = s16;
    tb.recn[tb.cur]++;
}

static void tb_up(uint32_t k)
{
    if (tb.state == BS_BEAT && tb.ropen[k]) {
        int32_t d = ((tb.pos + 0x8000) >> 16) - tb.rstart[k];
        tb.rec[tb.cur][tb.ropen[k] - 1u][2] = (uint8_t)(d < 1 ? 1 : d > 255 ? 255 : d);
    }
    tb.ropen[k] = 0;
}

/* a key down in BAND (the ISR): it plays the current part's sound; WAIT, BEAT: does it play a lit key? */
static void tb_down(uint32_t k)
{
    const trn_part_t *p = tb_part(tb.cur);
    uint32_t key = tb_key(p, k), note = tb_sound(p, key), e, j, hit = 0, lit = 0;
    trn.kn[k][0] = (uint8_t)note;
    trn.kc[k] = 1;
    trn.ktrk[k] = tb.cur;
    trn_on_note(&trk[tb.cur], note);
    if (tb.state == BS_BEAT && tb.pos > -tb_window())
        tb_rec_down(k, key);
    if ((tb.state == BS_LEARN || tb.state == BS_BEAT) && p->nev) {
        e = tb_group_end(p, tb.i);
        for (j = tb.i; j < e; j++)
            if (p->ev[3u * j + 1u] == key) {
                lit = 1;
                if (!((tb.got >> (j - tb.i)) & 1u)) {
                    hit = 1;
                    break;
                }
            }
        if (hit && tb.state == BS_BEAT && tb.pos < tb_group_t() - tb_window()) {
            trn_feedback(FB_EARLY);                  /* the right key, before its time: it stays lit */
        } else if (hit) {
            tb.got |= (uint8_t)(1u << (j - tb.i));
            if (tb.got == (uint8_t)((1u << (e - tb.i)) - 1u)) {
                trn_feedback(FB_YES);
                tb_next_group();
            }
        } else if (!lit) {                           /* (a lit key pressed twice: nothing) */
            if (tb.state == BS_LEARN)
                tb.misses++;
            trn_feedback(tb.state == BS_LEARN ? FB_TRY : FB_OOPS);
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
    if ((tb.state != BS_LEARN && tb.state != BS_BEAT && tb.state != BS_STOP) || !p->nev)
        return 0;
    e = tb_group_end(p, i);
    for (j = i; j < e; j++) {
        uint32_t b = 1u << (p->ev[3u * j + 1u] - TRN_KEY0);
        if (tb.state != BS_STOP && ((tb.got >> (j - i)) & 1u))
            d |= b;
        else
            m |= b;
    }
    *done = d;
    return m;
}

/* the keys of the step after the current one (bit k), 0 at the part's very end */
static uint32_t tb_next_keys(void)
{
    const trn_part_t *p = tb_part(tb.cur);
    uint32_t j, e, m = 0;
    if ((tb.state != BS_LEARN && tb.state != BS_BEAT) || !p->nev)
        return 0;
    j = tb_group_end(p, tb.i);
    if (j >= p->nev) {                              /* round again, or the part is done */
        if (tb.pass + 1u >= (tb.rep ? tb.rep : 1u))
            return 0;
        j = 0;
    }
    for (e = tb_group_end(p, j); j < e; j++)
        m |= 1u << (p->ev[3u * j + 1u] - TRN_KEY0);
    return m;
}

/* ------------------------------------------------------- main loop --- */
static void tb_load(void)
{
    const trn_band_t *b = tb_cur();
    uint32_t i;
    if (tb_loaded)
        return;
    for (i = 0; i < b->nparts; i++) {
        const trn_part_t *p = &b->part[i];
        track_t *t = &trk[i];
        uint32_t s = tb.snd[i], eng = p->engine, pre = p->preset;
        if (s && p->drums) {
            eng = ENGI_DRUM;
            pre = (s - 1u) % 4u;
        } else if (s) {
            eng = TRN_INST[(s - 1u) % TRN_NINST].engine;
            pre = TRN_INST[(s - 1u) % TRN_NINST].preset;
        }
        set_engine_of(t, eng);
        apply_preset_to(t, pre);
        if (!p->drums)
            t->p[P_VOICE] = V_POLY;
        t->p[P_AMODE] = 0;
    }
    trn.loaded[0] = trn.loaded[1] = 0;               /* (games 1 and 2 load theirs again) */
    tb_loaded = 1;
}

/* WAIT from the PART knob's part: the default, at once */
static void tb_auto(void)
{
    trn_reset_sound();
    trn.req_start = TM_WAIT + 1u;
}

static void tb_input(const int32_t *s)
{
    if (s[0]) {
        uint32_t i;
        tb.band = (uint8_t)trn_wrap(tb.band, s[0], TRN_NBAND);
        tb.part = 0;
        for (i = 0; i < 4u; i++)
            tb.snd[i] = 0;
        trn.speed[TG_BAND] = tb_cur()->bpm;
        tb_loaded = 0;
        tb_load();
    }
    if (s[1])
        tb.part = (uint8_t)trn_clamp(tb.part + s[1], 0, (int32_t)tb_nparts() - 1);
    if (s[0] || s[1])
        tb_auto();
    if (s[2])
        tb.rep = (uint8_t)trn_clamp(tb.rep + s[2], 1, 4);
}

/* ALGORITHM: the PART knob's part's sound (the song's, then each of ours; drums: the kits) */
static void tb_sound_turn(int32_t s)
{
    const trn_part_t *p = tb_part(tb.part);
    int32_t n = p->drums ? 5 : (int32_t)TRN_NINST + 1;
    tb.snd[tb.part % 4u] = (uint8_t)trn_wrap(tb.snd[tb.part % 4u], s, n);
    tb_loaded = 0;
    tb_load();
    tb_auto();
}

static const char *tb_sound_name(void)
{
    const trn_part_t *p = tb_part(tb.part);
    uint32_t s = tb.snd[tb.part % 4u], i;
    if (s)
        return p->drums ? TB_KIT[(s - 1u) % 4u] : TRN_INST[(s - 1u) % TRN_NINST].name;
    if (p->drums)
        return TB_KIT[p->preset % 4u];
    for (i = 0; i < TRN_NINST; i++)
        if (TRN_INST[i].engine == p->engine && TRN_INST[i].preset == p->preset)
            return TRN_INST[i].name;
    return p->preset == 7 && !p->engine ? "SUB BASS" : p->engine == 12 && p->preset == 2 ? "FM BASS" :
           p->engine == 0 && p->preset == 1 ? "SOFT PAD" : "SONG'S";
}

/* PLAY WATCH, REC BEAT, SEQ WAIT; the way that is playing again: back to WAIT */
static void tb_mode_button(uint32_t mode)
{
    trn_reset_sound();
    trn.req_start = (uint8_t)((tb.state != BS_STOP && tb.mode == mode && mode != TM_WAIT ? TM_WAIT : mode) + 1u);
}

static void tb_leds(uint8_t *nl, uint8_t *nd, uint8_t *nb)
{
    uint32_t done, m, k, nx = tb_next_keys();
    int playing = tb.state == BS_LISTEN || tb.state == BS_FINALE || tb.state == BS_WATCH;
    int hint = trn.fb == FB_TRY && fm1_ms - trn.fb_ms < 1500u;
    m = playing ? tb.lit : tb_targets(&done);
    for (k = 0; k < TRN_NKEY; k++) {
        if ((m >> k) & 1u)
            trn_put(hint && tb.state == BS_LEARN ? nb : nl, 14u + k);   /* after a wrong key: the lit ones breathe */
        else if ((nx >> k) & 1u)
            trn_put(nd, 14u + k);                    /* the next step: the faint glow */
    }
    trn_put(tb.state != BS_STOP && tb.mode == TM_WATCH ? nl : nd, panel.btn[B_PLAY]);
    trn_put(tb.state != BS_STOP && tb.mode == TM_BEAT ? nl : nd, panel.btn[B_REC]);
    trn_put(tb.state != BS_STOP && tb.mode == TM_WAIT ? nl : nd, panel.btn[B_SEQ]);
}

/* what to play, in words: KICK + HAT, or the notes' names */
static void tb_words(char *d, uint32_t n, uint32_t keys, const trn_part_t *p)
{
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

static void tb_view(trn_view_t *v)
{
    const trn_band_t *b = tb_cur();
    const trn_part_t *p = tb_part(tb.state == BS_STOP ? tb.part : tb.cur);
    uint32_t done, keys = tb_targets(&done), i, st = tb.state;
    int fbon = trn.fb && fm1_ms - trn.fb_ms < 800u;
    v->title = TRN_MODE[tb.mode % TM_N];
    v->tcol = TRN_MODEC[tb.mode % TM_N];
    trn_cat(v->name, sizeof v->name, b->name, 0);
    trn_cat(v->sub, sizeof v->sub, p->name, 0);
    v->subc = TRN_GOLD;
    if (st == BS_BEAT && tb.pos < 0) {
        int32_t c = ((-tb.pos) + 0x3FFFF) >> 18;
        trn_itoa(v->big, (uint32_t)(c > 0 ? c : 1));
        v->bigc = TRN_GOLD;
        trn_cat(v->msg, sizeof v->msg, "GET READY", 0);
    } else if (st == BS_LISTEN) {
        trn_cat(v->big, sizeof v->big, "LISTEN", 0);
        v->bigc = TRN_GOLD;
        trn_cat(v->msg, sizeof v->msg, "LISTEN TO YOUR BAND!", 0);
    } else if (st == BS_FINALE) {
        trn_cat(v->big, sizeof v->big, "YAY", 0);
        v->bigc = TRN_GOLD;
        trn_cat(v->msg, sizeof v->msg, "YOUR BAND!", 0);
        v->sub[0] = 0;
    } else if (st == BS_WATCH) {
        tb_words(v->big, sizeof v->big, tb.lit, p);
        v->bigc = TRN_GO;
        trn_cat(v->msg, sizeof v->msg, "WATCH AND LISTEN", 0);
    } else if (keys | done) {
        tb_words(v->big, sizeof v->big, keys | done, p);
        v->bigc = TRN_GO;
    }
    if (!v->msg[0]) {
        if (fbon) {
            trn_cat(v->msg, sizeof v->msg, TRN_FB[trn.fb % 6u], 0);
            v->msgc = TRN_FB_C[trn.fb % 6u];
        } else {
            trn_cat(v->msg, sizeof v->msg, st == BS_BEAT ? "PLAY ON THE CLICK" : "PLAY THE GREEN KEYS", 0);
        }
    }
    if (!v->msgc)
        v->msgc = T_MID;
    v->nchip = (uint8_t)b->nparts;
    for (i = 0; i < b->nparts && i < 4u; i++) {      /* the parts: green learned, yellow now, grey to come */
        uint32_t now = st == BS_STOP || st == BS_WATCH ? i == tb.part : i == tb.cur;
        v->chip[i] = b->part[i].name;
        v->chipc[i] = st == BS_WATCH || st == BS_FINALE || (((tb.learned >> i) & 1u) && st != BS_STOP) ? TRN_GO :
                      now ? TRN_GOLD : TRN_SQ_OFF;
    }
    if (st == BS_LEARN || st == BS_BEAT) {
        uint32_t all = (uint32_t)p->nev * (tb.rep ? tb.rep : 1u), at = (uint32_t)tb.pass * p->nev + tb.i;
        v->bar = (uint8_t)(all ? at * 16u / all : 0u);
    } else if (st != BS_STOP) {
        v->bar = (uint8_t)((uint32_t)(tb.step > 0 ? tb.step : 0) % tb_len() * 16u / tb_len());
    }
    v->barc = TRN_MODEC[tb.mode % TM_N];
    v->sqn[0] = "SONG";
    trn_itoa(v->sqv[0], tb.band + 1u);
    trn_cat(v->sqs[0], 12, "OF ", 0);
    trn_itoa(v->sqs[0] + 3, TRN_NBAND);
    v->sqn[1] = "PART";
    trn_cat(v->sqv[1], 12, b->part[tb.part % 4u].name, 0);
    {
        char *q = trn_itoa(v->sqs[1], tb.part + 1u);
        *q++ = '/';
        trn_itoa(q, b->nparts);
    }
    v->sqn[2] = "REPEAT";
    v->sqv[2][0] = (char)('0' + (tb.rep ? tb.rep : 1u));
    v->sqv[2][1] = 'X';
    trn_cat(v->sqs[2], 12, "TIMES", 0);
    v->sqn[3] = "";
    v->sqon[0] = v->sqon[1] = v->sqon[2] = 1;
}

static void tb_init(void)
{
    memset(&tb, 0, sizeof tb);
    tb.rep = 2;
    trn.speed[TG_BAND] = TRN_BANDS[0].bpm;
}

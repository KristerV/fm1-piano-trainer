/* SPDX-License-Identifier: GPL-3.0-only */
/* BEAT GAME, the audio side (runs in the audio ISR, from seq.c keyboard_block / events_block).
 *
 * Two games on SLOOP's sounds, taken over by the SEQ button (game_ui.c):
 *   SOLO (SEQ once, and the screensaver): a built-in beat loops on the drums, its keys light. Play along; when the
 *        sounds you play match the beat for a whole loop: YES!, and a new beat comes.
 *   DUO  (SEQ twice): four instruments, one at a time (DRUMS, BASS, GUITAR, VOICE). The leader plays something; when
 *        they have played the same thing twice in a row (1, 2 or 4 bars), it becomes a loop. The other player watches
 *        it play (its keys light) and joins in: a whole loop played right saves the part, and the band grows. The
 *        roles swap with each instrument. Four parts saved: the game is won (by both).
 *
 * The game keeps its own clock (in SLOOP's units: a beat is BEAT_U at any tempo), its own loops (the notes as played,
 * not on a grid) and plays them on SLOOP's tracks with trk_note_on / trk_note_off. SLOOP's transport stays stopped and
 * its patterns are never touched. */

enum { GM_OFF, GM_SOLO, GM_DUO };
enum { GS_LEAD, GS_COPY, GS_WIN };
enum { GF_NONE, GF_YES, GF_AGAIN, GF_LOOP, GF_WIN };   /* the screen's feedback word */
#define GM_BAR (4u * BEAT_U)
#define GM_NINST 4u
static const uint8_t GM_TRK[GM_NINST] = {TRK_DRUM, 0, 1, 2};  /* the instruments' tracks */
static const int8_t GM_OCT[GM_NINST] = {0, -2, -1, 0};        /* their octave on the keys (F3 + 12 x this) */

static volatile uint8_t gm_mode;          /* GM_* (0: SLOOP as usual) */
static volatile uint8_t gm_state;         /* DUO: GS_* */
static volatile uint8_t gm_inst;          /* DUO: the instrument being made (0..3) */
static volatile uint8_t gm_lead;          /* DUO: who leads it, 0 = P1, 1 = P2 */
static volatile uint8_t gm_first;         /* DUO: who led the first part of this game */
static volatile uint8_t gm_have;          /* DUO: bit per instrument saved */
static volatile uint8_t gm_fb;            /* GF_*, gm_fb_n counts up with each one (the screen shows it a while) */
static volatile uint32_t gm_fb_n;
static volatile uint8_t gm_beat;          /* SOLO: the built-in beat playing */
static volatile uint8_t gm_tol = 0;       /* how strict: 0 EASY, 1 OK, 2 HARD */
static volatile int8_t gm_oct;            /* OCT- / OCT+ */
static volatile uint8_t gm_req;           /* the UI asks (GQ_*), the ISR does it at its next block */
enum { GQ_NONE, GQ_AGAIN, GQ_NEXT, GQ_PREV, GQ_START };
static volatile uint32_t gm_lit, gm_dim;  /* the keys to light now, and the ones coming (the ISR writes, the UI shows) */
static volatile uint8_t gm_beatno;        /* the beat of the bar, 0..3 (the metronome on screen) */
static volatile uint8_t gm_loopbars;      /* the loop being copied / played: its bars, and the bar in it */
static volatile uint8_t gm_loopbar;

static uint32_t gm_bar, gm_u;             /* the game's clock: bars since it started, units into the bar */
static uint32_t gm_r0;                    /* DUO LEAD: the first bar the leader's playing counts from */
static uint32_t gm_cycles;                /* SOLO: loops of the beat since it started; gm_hitc: when a player played */
static uint32_t gm_quiet;                 /* SOLO: loops in a row nobody played in */
static uint32_t gm_yes_at;                /* SOLO: the loop a YES came in, + 1 (0 = none) */
static uint32_t gm_hit_age = 0xFFFFFFFFu; /* units since a key last went down */

/* a loop: the notes as played, times in units from its start (sorted) */
typedef struct { uint32_t t, dur; uint8_t key, note, vel, pad; } gev_t;
#define GL_MAX 64u
typedef struct { uint8_t n, bars; uint32_t org; gev_t e[GL_MAX]; } gloop_t;
static gloop_t gm_loop[GM_NINST];         /* DUO: the parts */
static gloop_t gm_sl;                     /* SOLO: the beat */

/* what the players played: the note-ons (and how long they were held), oldest first */
typedef struct { uint32_t bar, u, dur; uint8_t key, note, vel, open; } grec_t;
#define GR_MAX 128u
static grec_t gm_rec[GR_MAX];
static uint32_t gm_rn;                    /* note-ons so far (the ring holds the last GR_MAX) */
static uint8_t gm_kn[27], gm_kt[27];      /* each key down: the note and the track it plays */

/* notes the loops hold (their note-offs to come) */
#define GS_MAX 16u
static struct { uint8_t on, trk, note, key; uint32_t left; } gm_snd[GS_MAX];

static int32_t gm_tau(void)                /* the timing window, either side of a note */
{
    static const uint8_t D[3] = {4, 6, 10};
    return (int32_t)(BEAT_U / D[gm_tol % 3u]);
}
static uint32_t gm_note_of(uint32_t gi, uint32_t k)   /* key k on instrument gi */
{
    if (GM_TRK[gi] == TRK_DRUM)
        return LANE_NOTE[lane_of_key(k)];
    return (uint32_t)clamp(53 + (int32_t)k + 12 * (GM_OCT[gi] + gm_oct), 0, 127);
}
static uint32_t gm_key_lit(uint32_t gi, uint32_t key)  /* the key to light for a note played on key */
{
    return GM_TRK[gi] == TRK_DRUM ? key_of_lane(lane_of_key(key)) : key;
}
static uint32_t gm_live_inst(void)         /* the instrument the keys play now */
{
    return gm_mode == GM_DUO && gm_state != GS_WIN ? gm_inst : 0u;
}

/* ------------------------------------------------------------ the keys --- */
static void gm_key(uint32_t k, int down)
{
    if (down) {
        uint32_t gi = gm_live_inst(), note = gm_note_of(gi, k);
        grec_t *r = &gm_rec[gm_rn % GR_MAX];
        gm_kn[k] = (uint8_t)note;
        gm_kt[k] = GM_TRK[gi];
        trk_note_on(&trk[GM_TRK[gi]], note, 100);
        r->bar = gm_bar;
        r->u = gm_u;
        r->dur = 0;
        r->key = (uint8_t)gm_key_lit(gi, k);
        r->note = (uint8_t)note;
        r->vel = 100;
        r->open = (uint8_t)(k + 1u);
        gm_rn++;
        gm_hit_age = 0;
    } else {
        uint32_t i, n = gm_rn < GR_MAX ? gm_rn : GR_MAX;
        if (gm_kt[k] != TRK_DRUM && gm_kn[k])
            trk_note_off(&trk[gm_kt[k] % NTRK], gm_kn[k]);
        for (i = 0; i < n; i++) {                       /* its note-on: how long it was held */
            grec_t *r = &gm_rec[(gm_rn - 1u - i) % GR_MAX];
            if (r->open == k + 1u) {
                uint32_t d = (gm_bar - r->bar) * GM_BAR + gm_u - r->u;
                r->dur = r->bar + 8u > gm_bar ? d : GM_BAR;
                r->open = 0;
                break;
            }
        }
        gm_kn[k] = 0;
    }
}
static void __attribute__((noinline)) gm_keys(uint32_t cur, uint32_t prev)  /* seq.c keyboard_block, while a game runs */
{
    uint32_t ch = cur ^ prev, k;
    for (k = 0; k < 27u; k++)
        if ((ch >> k) & 1u)
            gm_key(k, (int)((cur >> k) & 1u));
}

/* ------------------------------------------------------ windows, match --- */
#define GW_MAX 64u
static int32_t gw_t[2][GW_MAX];
static uint8_t gw_n[2][GW_MAX];
/* the players' note-ons in [-tau, len - tau) from bar wb (units), into window w; their count */
static uint32_t gm_window(uint32_t w, uint32_t wb, uint32_t len, int32_t tau)
{
    uint32_t i, c = 0, n = gm_rn < GR_MAX ? gm_rn : GR_MAX;
    for (i = 0; i < n; i++) {                           /* oldest first */
        const grec_t *r = &gm_rec[(gm_rn - n + i) % GR_MAX];
        int32_t t;
        if (r->bar + 1u < wb || r->bar > wb + 8u)
            continue;
        t = (int32_t)((r->bar - wb) * GM_BAR) + (int32_t)r->u;   /* (r->bar = wb - 1: negative, as int32) */
        if (t < -tau || t >= (int32_t)len - tau)
            continue;
        if (c < GW_MAX) {
            gw_t[w][c] = t;
            gw_n[w][c] = r->note;
            c++;
        }
    }
    return c;
}
/* a loop's notes into window w, as a window holds them: [-tau, len - tau) (sorted again). only: keep only the notes
 * in window 1 (SOLO: the sounds the player chose to play) */
static uint32_t gm_loop_window(uint32_t w, const gloop_t *l, int32_t tau, uint32_t only_n)
{
    uint32_t i, j, c = 0, len = l->bars * GM_BAR;
    for (i = 0; i < l->n && c < GW_MAX; i++) {
        int32_t t = (int32_t)l->e[i].t;
        if (t >= (int32_t)len - tau)
            t -= (int32_t)len;
        if (only_n) {
            for (j = 0; j < only_n; j++)
                if (gw_n[1][j] == l->e[i].note)
                    break;
            if (j == only_n)
                continue;
        }
        gw_t[w][c] = t;
        gw_n[w][c] = l->e[i].note;
        c++;
    }
    for (i = 1; i < c; i++)                               /* (insertion sort: a wrapped note goes first) */
        for (j = i; j > 0 && gw_t[w][j - 1] > gw_t[w][j]; j--) {
            int32_t tt = gw_t[w][j];
            uint8_t nn = gw_n[w][j];
            gw_t[w][j] = gw_t[w][j - 1], gw_n[w][j] = gw_n[w][j - 1];
            gw_t[w][j - 1] = tt, gw_n[w][j - 1] = nn;
        }
    return c;
}
/* windows 0 and 1 hold the same: as many notes, each sound's k-th hit within tau of the other's k-th */
static int gm_match(uint32_t a, uint32_t b, int32_t tau)
{
    uint32_t i, j;
    if (a != b || !a)
        return 0;
    for (i = 0; i < a; i++) {
        uint32_t occ = 0, seen = 0;
        int32_t d;
        for (j = 0; j < i; j++)
            occ += gw_n[0][j] == gw_n[0][i];
        for (j = 0; j < b; j++)
            if (gw_n[1][j] == gw_n[0][i] && seen++ == occ)
                break;
        if (j == b)
            return 0;
        d = gw_t[0][i] - gw_t[1][j];
        if (d > tau || d < -tau)
            return 0;
    }
    return 1;
}
static void gm_say(uint32_t f)
{
    gm_fb = (uint8_t)f;
    gm_fb_n++;
}

/* --------------------------------------------------------------- loops --- */
static void gm_loop_sort(gloop_t *l)
{
    uint32_t i, j;
    for (i = 1; i < l->n; i++)
        for (j = i; j > 0 && l->e[j - 1].t > l->e[j].t; j--) {
            gev_t e = l->e[j];
            l->e[j] = l->e[j - 1];
            l->e[j - 1] = e;
        }
}
/* the leader's last `bars` bars (to bar B) into loop l, starting at bar B */
static void gm_loop_take(gloop_t *l, uint32_t B, uint32_t bars, int32_t tau)
{
    uint32_t i, n = gm_rn < GR_MAX ? gm_rn : GR_MAX, wb = B - bars, len = bars * GM_BAR;
    l->n = 0;
    l->bars = (uint8_t)bars;
    l->org = B;
    for (i = 0; i < n && l->n < GL_MAX; i++) {
        const grec_t *r = &gm_rec[(gm_rn - n + i) % GR_MAX];
        int32_t t;
        uint32_t d;
        gev_t *e;
        if (r->bar + 1u < wb || r->bar > B)
            continue;
        t = (int32_t)((r->bar - wb) * GM_BAR) + (int32_t)r->u;
        if (t < -tau || t >= (int32_t)len - tau)
            continue;
        e = &l->e[l->n++];
        e->t = (uint32_t)(t < 0 ? t + (int32_t)len : t);
        d = r->open ? (gm_bar - r->bar) * GM_BAR + gm_u - r->u : r->dur;   /* (still held: as long as so far) */
        if (d < BEAT_U / 8u)
            d = BEAT_U / 8u;
        if (d > len - BEAT_U / 8u)
            d = len - BEAT_U / 8u;
        e->dur = d;
        e->key = r->key;
        e->note = r->note;
        e->vel = r->vel;
    }
    gm_loop_sort(l);
}

/* the built-in beats (SOLO, the screensaver): one or two bars of 16ths a sound; x a hit, o a soft one */
typedef struct { const char *name; uint8_t bpm; const char *lanes; } gbeat_t;
/* K kick, S snare, C clap, H hat, O open hat, R rim, L low tom, T high tom, Y ride, Z shaker, G conga, B cowbell */
static const gbeat_t GM_BEATS[] = {
    {"EASY", 80, "K:x.......x.......|S:....x.......x..."},
    {"ROCK", 100, "K:x.......x.x.....|S:....x.......x...|H:x.x.x.x.x.x.x.x."},
    {"POP", 117, "K:x.......x.......|S:....x.......x...|H:x.x.x.x.x.x.x.x."},
    {"HIP HOP", 90, "K:x......x..x.....|S:....x.......x...|H:x.x.x.x.x.x.x.x."},
    {"DISCO", 118, "K:x...x...x...x...|S:....x.......x...|H:x...x...x...x...|O:..x...x...x...x."},
    {"HOUSE", 124, "K:x...x...x...x...|C:....x.......x...|O:..x...x...x...x."},
    {"FUNK", 100, "K:x..x...x..x.....|S:....x..o.o..x...|H:x.x.x.x.x.x.x.x."},
    {"REGGAETON", 96, "K:x...x...x...x...|S:...x..x....x..x."},
    {"TRAP", 70, "K:x......x........x.....x.x......|S:........x...............x.......|H:x.x.x.x.x.x.x.x.x.x.x.x.xxxxx.x."},
    {"REGGAE", 76, "K:........x.......|R:........x.......|H:..x...x...x...x."},
    {"BOSSA", 120, "K:x..x....x..x....|R:x..x..x...x..x..|Z:x.x.x.x.x.x.x.x."},
    {"MARCH", 110, "K:x.......x.......|S:x.xxx.x.x.xxx.x."},
    {"SAMBA", 100, "K:x..xx..xx..xx..x|Z:xxxxxxxxxxxxxxxx|B:x.x..x.x.x.x..x."},
    {"AFRO", 105, "K:x.....x...x.....|C:....x.......x...|G:..x..x.x..x..x.x"},
    {"TOMS", 100, "K:x.......x.......|L:x..x..x.x..x..x.|T:..x..x....x..x.."},
    {"COWBELL", 110, "K:x...x...x...x...|S:....x.......x...|B:x.x.x.x.x.x.x.x."},
};
#define GM_NBEATS (sizeof GM_BEATS / sizeof GM_BEATS[0])
static uint32_t gm_lane_of(char c)
{
    switch (c) {
    case 'K': return 0;
    case 'S': return 2;
    case 'C': return 3;
    case 'H': return 4;
    case 'O': return 5;
    case 'R': return 7;
    case 'L': return 9;
    case 'T': return 10;
    case 'Y': return 12;
    case 'Z': return 13;
    case 'G': return 14;
    default: return 15;                                  /* B */
    }
}
static void gm_beat_load(uint32_t b, uint32_t org)
{
    const char *s = GM_BEATS[b % GM_NBEATS].lanes;
    gloop_t *l = &gm_sl;
    l->n = 0;
    l->bars = 1;
    l->org = org;
    while (*s) {
        uint32_t lane = gm_lane_of(*s), st = 0;
        s += 2;                                          /* "K:" */
        for (; *s && *s != '|'; s++, st++) {
            gev_t *e;
            if ((*s != 'x' && *s != 'o') || l->n >= GL_MAX)
                continue;
            e = &l->e[l->n++];
            e->t = st * (BEAT_U / 4u);
            e->dur = BEAT_U / 6u;
            e->key = (uint8_t)key_of_lane(lane);
            e->note = LANE_NOTE[lane];
            e->vel = *s == 'x' ? 100 : 55;
        }
        if (st > 16u)
            l->bars = (uint8_t)((st + 15u) / 16u);
        if (*s == '|')
            s++;
    }
    gm_loop_sort(l);
    gm_beat = (uint8_t)(b % GM_NBEATS);
    song.g[G_BPM] = GM_BEATS[gm_beat].bpm;
    gm_cycles = 0;
    gm_quiet = 0;
    gm_yes_at = 0;
}

/* a loop's phase (units into it) at the clock (bar, u) */
static uint32_t gm_phase(const gloop_t *l, uint32_t bar, uint32_t u)
{
    return bar >= l->org ? ((bar - l->org) % l->bars) * GM_BAR + u : u;
}
static void gm_snd_on(uint32_t ti, const gev_t *e, uint32_t vel)
{
    uint32_t i;
    trk_note_on(&trk[ti], e->note, vel);
    for (i = 0; i < GS_MAX; i++)
        if (!gm_snd[i].on) {
            gm_snd[i].on = 1;
            gm_snd[i].trk = (uint8_t)ti;
            gm_snd[i].note = e->note;
            gm_snd[i].key = e->key;
            gm_snd[i].left = e->dur;
            return;
        }
}
/* a note of a silent loop: only its key lights (as long as it would sound) */
static void gm_snd_lit(const gev_t *e)
{
    uint32_t i;
    for (i = 0; i < GS_MAX; i++)
        if (!gm_snd[i].on) {
            gm_snd[i].on = 2;                            /* (2: nothing sounds, nothing to end) */
            gm_snd[i].trk = 0xFF;
            gm_snd[i].note = e->note;
            gm_snd[i].key = e->key;
            gm_snd[i].left = e->dur < BEAT_U / 6u ? BEAT_U / 6u : e->dur;
            return;
        }
}
/* play loop l on track ti from the clock (b0, u0) to (b1, u1); light: its keys go to gm_lit / gm_dim; vpct 0: silent
 * (its keys still light) */
static void gm_play(const gloop_t *l, uint32_t ti, uint32_t b0, uint32_t u0, uint32_t b1, uint32_t u1, uint32_t vpct,
                    int light, uint32_t *dim)
{
    uint32_t i, len = l->bars * GM_BAR, p0, p1;
    if (!l->n || b1 < l->org)
        return;
    p0 = b0 >= l->org ? gm_phase(l, b0, u0) : 0u;
    p1 = gm_phase(l, b1, u1);
    for (i = 0; i < l->n; i++) {
        uint32_t t = l->e[i].t;
        if (p1 >= p0 ? (t >= p0 && t < p1) : (t >= p0 || t < p1)) {
            if (vpct)
                gm_snd_on(ti, &l->e[i], l->e[i].vel * vpct / 100u);
            else
                gm_snd_lit(&l->e[i]);
        }
        if (light) {                                     /* coming in the next half beat: glows */
            uint32_t ahead = (t + len - p1) % len;
            if (ahead < BEAT_U / 2u)
                *dim |= 1u << (l->e[i].key % 27u);
        }
    }
}
static void gm_all_off(void)
{
    uint32_t i;
    for (i = 0; i < GS_MAX; i++)
        if (gm_snd[i].on) {
            if (gm_snd[i].on == 1u && gm_snd[i].trk != TRK_DRUM)
                trk_note_off(&trk[gm_snd[i].trk % NTRK], gm_snd[i].note);
            gm_snd[i].on = 0;
        }
}

/* ---------------------------------------------------------- the rounds --- */
static void gm_lead_start(uint32_t from_bar)
{
    gm_state = GS_LEAD;
    gm_r0 = from_bar;
}
static void gm_duo_start(void)
{
    gm_all_off();
    gm_have = 0;
    gm_inst = 0;
    gm_lead = gm_first;
    gm_lead_start(gm_bar);
    gm_say(GF_NONE);
}
/* DUO, a new bar B: did the leader play the same thing twice? (1, 2 or 4 bars) */
static void gm_lead_bar(uint32_t B)
{
    static const uint8_t LB[3] = {1, 2, 4};
    int32_t tau = gm_tau();
    uint32_t i;
    for (i = 0; i < 3u; i++) {
        uint32_t L = LB[i], a, b;
        if (B < gm_r0 + 2u * L)
            continue;
        a = gm_window(0, B - L, L * GM_BAR, tau);          /* the last time */
        b = gm_window(1, B - 2u * L, L * GM_BAR, tau);     /* the time before */
        if (a >= 2u && gm_match(a, b, tau)) {
            gm_loop_take(&gm_loop[gm_inst], B, L, tau);
            gm_state = GS_COPY;
            gm_hit_age = 0xFFFFFFFFu;                    /* (the leader's playing: the loop is heard from the start) */
            gm_say(GF_LOOP);
            return;
        }
    }
}
/* DUO COPY / SOLO, loop l just went round (at bar B): did the player play it? */
static int gm_judge(const gloop_t *l, uint32_t B, int lenient, uint32_t *played)
{
    int32_t tau = gm_tau();
    uint32_t len = l->bars * GM_BAR, b = gm_window(1, B - l->bars, len, tau), a;
    *played = b;
    if (!b)
        return 0;
    if (lenient && b < (l->n < 4u ? l->n : 4u))
        return 0;                                          /* (SOLO: at least 4 hits of it, or all of a short one) */
    a = gm_loop_window(0, l, tau, lenient ? b : 0u);
    return gm_match(a, b, tau);
}
static void gm_bar_event(uint32_t B)
{
    uint32_t played;
    if (gm_mode == GM_SOLO) {
        const gloop_t *l = &gm_sl;
        if (B <= l->org || (B - l->org) % l->bars)
            return;
        gm_cycles++;
        if (gm_yes_at && gm_cycles >= gm_yes_at + 2u) {    /* two loops after a YES: the next beat */
            gm_beat_load(gm_beat + 1u, B);
            return;
        }
        if (gm_judge(l, B, 1, &played) && !gm_yes_at) {
            gm_say(GF_YES);
            gm_yes_at = gm_cycles;
        }
        gm_quiet = played ? 0u : gm_quiet + 1u;
        if (gm_quiet >= 8u)                                 /* nobody plays: another beat now and then */
            gm_beat_load(gm_beat + 1u, B);
        return;
    }
    switch (gm_state) {
    case GS_LEAD:
        gm_lead_bar(B);
        break;
    case GS_COPY: {
        const gloop_t *l = &gm_loop[gm_inst];
        if (B < l->org + 2u * l->bars || (B - l->org) % l->bars)
            break;                                          /* (its first time round is to listen: not judged, the
                                                             * leader may still be finishing) */
        if (gm_judge(l, B, 0, &played)) {
            gm_have |= (uint8_t)(1u << gm_inst);
            if (gm_inst + 1u >= GM_NINST) {
                gm_state = GS_WIN;
                gm_say(GF_WIN);
                gm_first ^= 1u;                               /* (the next game: the other one leads first) */
            } else {
                gm_inst++;
                gm_lead ^= 1u;
                gm_lead_start(B);
                gm_say(GF_YES);
            }
        } else if (played) {
            gm_say(GF_AGAIN);
        }
        break;
    }
    default:
        break;
    }
}

/* the UI's asks */
static void gm_do_req(void)
{
    uint32_t r = gm_req;
    if (!r)
        return;
    gm_req = GQ_NONE;
    switch (r) {
    case GQ_START:                                           /* (game_ui.c: a game starts) */
        gm_all_off();
        gm_bar = 0;
        gm_u = 0;
        gm_rn = 0;
        memset(gm_kn, 0, sizeof gm_kn);
        gm_say(GF_NONE);
        if (gm_mode == GM_SOLO)
            gm_beat_load(gm_beat, 0);
        else
            gm_duo_start();
        break;
    case GQ_AGAIN:
        if (gm_mode == GM_SOLO) {
            gm_beat_load(gm_beat, gm_bar + 1u);
        } else if (gm_state == GS_WIN) {
            gm_duo_start();
            gm_lead_start(gm_bar + 1u);
        } else {
            gm_all_off();
            gm_lead_start(gm_bar + 1u);                      /* the leader plays it again (from the next bar) */
            gm_say(GF_NONE);
        }
        break;
    case GQ_NEXT:
    case GQ_PREV:
        if (gm_mode == GM_SOLO)
            gm_beat_load(gm_beat + (r == GQ_NEXT ? 1u : GM_NBEATS - 1u), gm_bar + 1u);
        break;
    default:
        break;
    }
}

/* every audio block while a game runs (seq.c events_block): n samples */
static void __attribute__((noinline)) gm_block(uint32_t n)
{
    uint32_t b0, u0, adv = n * (uint32_t)song.g[G_BPM], i, dim = 0, lit = 0, beat0, show;
    gm_do_req();
    b0 = gm_bar;
    u0 = gm_u;
    beat0 = gm_u / BEAT_U;
    if (gm_hit_age < 0xF0000000u)
        gm_hit_age += adv;
    gm_u += adv;
    while (gm_u >= GM_BAR) {
        gm_u -= GM_BAR;
        gm_bar++;
    }
    for (i = b0 + 1u; i <= gm_bar; i++)                      /* (first: a loop made on this bar plays from it) */
        gm_bar_event(i);
    /* the tracks whose notes light: SOLO the beat, COPY the part to copy, WIN all of them, LEAD none */
    show = gm_mode == GM_SOLO ? 1u << TRK_DRUM : gm_state == GS_COPY ? 1u << GM_TRK[gm_inst] :
           gm_state == GS_WIN ? 15u : 0u;
    for (i = 0; i < GS_MAX; i++)                             /* the loops' notes that end */
        if (gm_snd[i].on) {
            if (gm_snd[i].left > adv) {
                gm_snd[i].left -= adv;
                if (gm_snd[i].on == 2u || ((show >> gm_snd[i].trk) & 1u))
                    lit |= 1u << (gm_snd[i].key % 27u);
            } else {
                if (gm_snd[i].on == 1u && gm_snd[i].trk != TRK_DRUM)
                    trk_note_off(&trk[gm_snd[i].trk % NTRK], gm_snd[i].note);
                gm_snd[i].on = 0;
            }
        }
    if (gm_mode == GM_SOLO) {
        gm_play(&gm_sl, TRK_DRUM, b0, u0, gm_bar, gm_u, 100u, 1, &dim);
        gm_loopbars = gm_sl.bars;
        gm_loopbar = (uint8_t)(gm_phase(&gm_sl, gm_bar, gm_u) / GM_BAR);
    } else {
        for (i = 0; i < GM_NINST; i++) {
            int target = gm_state == GS_COPY && i == gm_inst;
            if (!((gm_have >> i) & 1u) && !target)
                continue;
            /* the part to copy: quiet while the copier plays (they hear themselves; its keys still light), back after a
             * bar of nobody playing */
            gm_play(&gm_loop[i], GM_TRK[i], b0, u0, gm_bar, gm_u, !target ? 100u : gm_hit_age < GM_BAR ? 0u : 80u, target,
                    &dim);
        }
        if (gm_state == GS_COPY) {
            gm_loopbars = gm_loop[gm_inst].bars;
            gm_loopbar = (uint8_t)(gm_phase(&gm_loop[gm_inst], gm_bar, gm_u) / GM_BAR);
        } else {
            gm_loopbars = 0;
        }
        if ((gm_u / BEAT_U != beat0 || gm_bar != b0) && gm_state != GS_WIN)
            click_on(gm_u < BEAT_U);                         /* the click, on each beat (not once won) */
    }
    gm_lit = lit | fm1_in.notes;
    gm_dim = dim & ~gm_lit;
    gm_beatno = (uint8_t)(gm_u / BEAT_U);
}

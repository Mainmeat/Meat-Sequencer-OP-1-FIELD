/* meat for the OP-1 Field (open-field, level 5 sequencer): Meat, ported from the original OP-1's meat.opmod. A drum
 * and synth recorder that shows what you played on a simple grid: every hit lands on the grid (quantised to a 16th),
 * then each part (a row: a drum key, or on the synth a note) gets its own swing, feel, length, level or pitch, a
 * MIDI-delay "drrr", a mute, and its own loop length (polymeter). Choose it in the synth's or the drum's sequencer
 * list; each keeps its own take, saved to the unit and back after a restart.
 *
 * Its controls are the OG's. On its page (the sequencer screen):
 *   rec              a bar's count-in with a click (4 3 2 1 on the screen), then everything you play is recorded round
 *                    the loop, a click on every beat: each time round you hear what you played and can add more. Rec
 *                    while it plays adds on top (overdub); rec again stops adding. Rec in the count-in calls it off. A
 *                    hit in the count-in's last half beat lands on the one
 *   play             loops the take from the top; while it runs, stops it      stop  stops     shift + stop  clears
 *   the sequencer key  turns meat off and on, as the unit's own sequencers (the base's): off, it stops, and rec and
 *                    play do nothing until it is on again
 *   blue             the part: all, or one row (a blue frame round it)
 *   yellow           swing of the part, 50% straight to 75% (a part new to a take starts in its groove: the swing and
 *                    feel of the part with the most hits)
 *   white            feel of the part: uptight, on beat, lazy
 *   red              on "all", the loop's length in steps, 1 to 64; with a part chosen,
 *                    that part's own loop (polymeter): a sixteenth a click, either way
 *   keys 1 to 4 under the screen (the sequencer on), or shift + a knob push: sequences 1 to 4, at once
 *   blue push        mute the part (on "all": all, or all back)
 *   yellow push      latch: a key starting the loop off the page (into the tape, say) leaves it going when let go
 *   red push         the bars reset: every part's loop back to the whole loop, all in line
 *   shift + blue     the part's note length: blip, tiny, snip, short, as played, medium, long, longer, full. On the
 *                    drum a shortened hit is cut even when its sample is set to play once (a gate on the drum)
 *   shift + green    on the synth, the part's pitch (a note name, up or down); on the drum, its level (full to silent)
 *   shift + white    drrr: echoes in time, a 4th, 8th, 16th or 32nd apart, 1 to 4 of them (fully left: off)
 *   shift + red      the eraser: a cursor that erases the chosen part's hits (or every row's) as it rolls over them, a
 *                    sixteenth a click
 * Off its page, with meat on and a take there, a key held plays the loop from the top, transposed from c by the key, as
 * pattern (the synth's notes; the drum's sound through a pitch shifter, the unit having no pitch for a drum note); let
 * go and it stops. While it loops from play, a key starts it again from the top.
 *
 * It takes every key while it is the sequencer, plays the notes itself (so it knows how long each was held), and
 * changes no place of the firmware. */
#include "card_c.h"

typedef unsigned int u32;

extern const Op1fCard op1f_card_meat OP1F_NAMED("op1f_card_meat");
/* the names the base finds them by (a C name on the Blackfin would gain an underscore) */
int meat_key(const Op1fKey *e) OP1F_NAMED("meat_key");
void meat_run(unsigned host, unsigned how) OP1F_NAMED("meat_run");
void meat_tick(const Op1fTick *t) OP1F_NAMED("meat_tick");
void meat_shown(unsigned where, unsigned how) OP1F_NAMED("meat_shown");
int meat_input(const Op1fInput *e) OP1F_NAMED("meat_input");
void meat_frame(const Op1fFrame *now) OP1F_NAMED("meat_frame");
void meat_click(const Op1fBlock *now) OP1F_NAMED("meat_click");
void meat_gate(const Op1fBlock *now) OP1F_NAMED("meat_gate");

#define PPQ       96                        /* the base's pulses a beat */
#define STEP      24                        /* a sixteenth, in pulses */
#define MAXSTEPS  64                        /* four bars */
#define MAXHITS   256                       /* a take's hits, per instrument */
#define ROWS      24
#define QLEN      64                        /* the keys' queue */
enum { STOPPED, PLAY, OVERDUB, COUNTIN };
#define BAR (4 * PPQ)                       /* the count-in: a bar */

struct hit {
    short pos;                              /* pulses into its loop, as played */
    short gate;                             /* pulses held */
    short eff;                              /* where it plays now (quantised, swung, felt), or -1 */
    unsigned char row, note, vel, fresh;
};

struct bank {
    struct hit hits[MAXHITS];
    int nhits;
    signed char swing[ROWS], feel[ROWS], len[ROWS], pitch[ROWS], lvl[ROWS], drrr[ROWS];
    unsigned char mute[ROWS], plen[ROWS];   /* plen: the part's own loop in sixteenths, 0 the whole */
    unsigned char row_note[ROWS], nrows;    /* the synth: each row's note */
    int steps;                              /* the loop's length in sixteenths, 1 .. 64 */
    volatile int sel;                       /* -1 all, or a row */
    volatile int state;
    int pos;                                /* pulses into the loop, -1 before the one */
    int ppos[ROWS];                         /* each shortened part's own place */
    int off_left[ROWS];                     /* pulses until each row's playing note ends */
    unsigned char off_note[ROWS];
    unsigned char live_note[32];            /* each held key's note + 1 */
    int open_hit[32];                       /* the hit each held key is recording, or -1 */
    int transpose, trig_keys;               /* off the page: keys playing the loop */
};
static struct bank banks[2];
/* Eight sequences for each instrument, on the keys 1 to 8: the one playing lives in banks[], the others here. A key
 * switches at the next bar, in time (shift + a key: at once), the new one carrying on from the same place in the bar. */
#define NSEQ 8
#define NUSED 4 /* the four knobs pressed choose sequences 1 to 4 */
static struct bank store[2][NSEQ];
static int cur[2];                          /* the sequence playing, 0 .. 7 */
static volatile int want[2] = { -1, -1 };   /* the one asked for, -1 none */
static volatile int want_now[2];
static volatile u32 n_keydowns, n_shiftdowns, n_asks, n_switches, n_offpage;   /* (for the log) */            /* asked with shift: at once */
static unsigned char filled[2];             /* (for the page: which of the eight hold something) */
static unsigned seq_keys_down;
/* Shift + some keys never reach a sequencer: the unit takes them first (on the drum, shift + the first keys go to the
 * kit). The page's input function sees every key before that, by the unit's own number for it, so meat learns which
 * number is which keyboard key from the keys played (the input first, then the same key as a note), and takes
 * shift + those there. */
static volatile int raw_last = -1;          /* the unit's number of the last keyboard key that went down */
static volatile unsigned char raw_key[64];  /* the unit's number to the keyboard's key + 1 (0: not known yet) */
static volatile unsigned raw_taken[2];      /* the unit's numbers taken for a sequence: their ups taken too */              /* the keyboard's keys pressed to choose a sequence: their ups taken too */
/* the keys that choose the eight sequences: the 4th to the 8th of the keys 1 to 8 along the keyboard (the unit keeps
 * shift + the first three to itself on the drum: they go to the kit), the keyboard's key (0 .. 23) to its sequence, or -1 */
static const signed char WHITE8[24] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
                                        -1, -1, -1, -1, -1 };   /* (no keyboard key chooses a sequence now: the knobs do) */   /* the keyboard starts at F: its white keys 0 2 4 6 7 9 11 12 ..., the 4th (B) to the 8th (F) */
static volatile unsigned keys_seen[8], keys_n;   /* (the log: keys pressed on the page that meat does not use) */
static volatile u32 take_ver;
static volatile int latch[2];               /* the yellow knob pressed: a key that starts the loop off the page leaves it going */
static volatile int enabled[2];             /* the sequencer key's on (run ON, or ticks coming) and off (run STOP) */
static int cpos[2];                         /* pulses into the count-in */
static int by_keys[2];                      /* the loop was started by a key held off the page: it stops with it */
static int ring_hold;                       /* pulses left in which a just-played full hit is not cut by the gate */
static volatile int gate_left[2] = { -1, -1 };   /* the drum's gate: -1 open, > 0 pulses a shortened hit has left, 0 shut */               /* anything in a take changed: the page redraws, the save waits */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void words_copy(void *to, const void *from, unsigned bytes)   /* no memcpy in a pack: word by word */
{
    unsigned *t = (unsigned *)to;
    const unsigned *f = (const unsigned *)from;
    for (unsigned i = 0; i < (bytes >> 2); ++i)
        t[i] = f[i];
}

static void clear_bank(struct bank *b);
static void bank_ready(struct bank *b)      /* the first time: an empty take of two bars */
{
    if (b->steps)
        return;
    clear_bank(b);
    b->steps = 32;
    b->pos = -1;
    for (int k = 0; k < 32; ++k)
        b->open_hit[k] = -1;
}

/* ---------------------------------------------------------------- where a hit plays */

static int part_loop(const struct bank *b, int row)
{
    const int n = b->plen[row];
    return n > 0 && n < b->steps ? n * STEP : b->steps * STEP;
}

/* quantised to its sixteenth, then swing (the odd sixteenths pushed toward the next), then feel (all of them, up to a
 * 32nd either way), wrapped into its loop. No division: a sixteenth by a multiply, the shares by multiplies. */
static int place(const struct bank *b, int p, int row)
{
    int n = ((p + STEP / 2) * 2731) >> 16; /* (p + 12) / 24 */
    int x = n * STEP;
    if (n & 1)
        x = (n - 1) * STEP + ((b->swing[row] * 31457 + 32768) >> 16);   /* 48 x swing / 100: 24 straight, 36 at 75 */
    const int f = b->feel[row];
    const int m = ((f < 0 ? -f : f) * 7864 + 32768) >> 16;               /* 12 x |feel| / 100 */
    x += f < 0 ? -m : m;
    const int L = part_loop(b, row);
    while (x < 0)
        x += L;
    while (x >= L)
        x -= L;
    return x;
}

static void place_all(struct bank *b)
{
    for (int i = 0; i < b->nhits; ++i) {
        struct hit *h = &b->hits[i];
        h->eff = h->pos < part_loop(b, h->row) ? (short)place(b, h->pos, h->row) : (short)-1;
    }
    take_ver = take_ver + 1;
}

static void part_plain(struct bank *b, int r)
{
    if (b->swing[r] < 50 || b->swing[r] > 75)
        b->swing[r] = 50;                   /* (the swing is the same in every sequence: a clear keeps it) */
    b->feel[r] = 0;
    b->len[r] = 0;
    b->pitch[r] = 0;
    b->lvl[r] = 0;
    b->drrr[r] = 0;
    b->mute[r] = 0;
    b->plen[r] = 0;
}

static void clear_bank(struct bank *b)
{
    b->nhits = 0;
    b->nrows = 0;
    b->sel = -1;
    for (int r = 0; r < ROWS; ++r)
        part_plain(b, r);
    take_ver = take_ver + 1;
}

/* ---------------------------------------------------------------- the notes */

#define LEN_MIN (-4)
#define LEN_MAX 4
static const short LEN_P[9] = { 1, 2, 3, 6, 0, 24, 48, 96, 384 };       /* pulses; 0: as played */
static const char *const LEN_WORD[9] = { "blip", "tiny", "snip", "short", "as played", "medium", "long", "longer", "full" };
#define LVL_MAX 5
static const unsigned char LVL_128[LVL_MAX + 1] = { 128, 100, 74, 51, 28, 0 };
static const char *const LVL_WORD[LVL_MAX + 1] = { "full", "loud", "medium", "soft", "quiet", "silent" };
static const short DRRR_P[4] = { 96, 48, 24, 12 };

/* drrr's echoes waiting: heard, never in the take */
#define NECHO 32
static struct echo { int left, gap, len, reps; unsigned char host, row, note, vel; } echoes[NECHO];

static void note_end(struct bank *b, int row)
{
    if (b->off_left[row]) {
        op1f_note_off(&op1f_card_meat, b->off_note[row], 0);
        b->off_left[row] = 0;
    }
}

static volatile u32 st_short, st_refused;
static void note_start(struct bank *b, int row, int note, int vel, int len)
{
    note_end(b, row);
    note = clampi(note, 0, 127);
    vel = clampi(vel, 1, 127);
    if (op1f_note_on(&op1f_card_meat, (unsigned)note, (unsigned)vel, 0)) {
        b->off_note[row] = (unsigned char)note;
        b->off_left[row] = len < 1 ? 1 : len;
        if (b->len[row])
            st_short = st_short + 1;
    } else
        st_refused = st_refused + 1;
}

static void release_all(struct bank *b)
{
    for (int r = 0; r < ROWS; ++r)
        note_end(b, r);
    for (int i = 0; i < NECHO; ++i)
        echoes[i].reps = 0;
}

/* ---------------------------------------------------------------- the click, mixed into the master (a stage) */
static volatile u32 click_n;
static volatile int click_accent;
static u32 click_seen;
static int ck_y1, ck_y2, ck_c, ck_env;

static void click(int accent)
{
    click_accent = accent;
    click_n = click_n + 1;
}

static int sat_add(int a, int b)            /* a + b, held at full scale */
{
    const int s = (int)((u32)a + (u32)b);
    if (a >= 0 && b >= 0 && s < 0)
        return 0x7fffffff;
    if (a < 0 && b < 0 && s >= 0)
        return (int)0x80000000u;
    return s;
}

/* As the OG: 2 kHz and louder on the bar's first beat, 1.2 kHz on the others, about -26 dB, gone in some 15 ms. */
void meat_click(const Op1fBlock *now)
{
    if (now->bytes < 36u || now->frames != 64u)
        return;
    if (click_seen != click_n) {
        click_seen = click_n;
        if (click_accent) {
            ck_c = 31443;                   /* 2 cos(w), Q14 */
            ck_y1 = 9221;                   /* sin(w), Q15 */
            ck_env = 32767;
        } else {
            ck_c = 32289;
            ck_y1 = 5584;
            ck_env = 20000;
        }
        ck_y2 = 0;
    }
    if (ck_env < 40)
        return;
    int *l = now->left, *rr = now->right;
    for (int i = 0; i < 64; ++i) {
        const int y = ((ck_c * ck_y1) >> 14) - ck_y2;
        ck_y2 = ck_y1;
        ck_y1 = y;
        int sm = (((y * ck_env) >> 15) * 1640) >> 15;   /* about -26 dB: well under the music */
        sm = sm > 32767 ? 32767 : sm < -32768 ? -32768 : sm;
        ck_env = (ck_env * 32718) >> 15;
        l[i] = sat_add(l[i], sm << 16);
        rr[i] = sat_add(rr[i], sm << 16);
    }
}

/* The drum after its effect, its own stage:
 *  - played from the keys (off the page, a key held), the drum's sound moves to that key's pitch, from c, as the synth's
 *    notes do (the unit cannot transpose a drum note itself): a two-tap pitch shifter, its taps crossfading, like a
 *    tape varispeed with a short loop of 23 ms; it fades in and out over a block
 *  - the gate, as the OG: shut, quickly but without a click, while it is shut, so a shortened hit stops even when its
 *    sample is set to play once whatever the key does. Opens fast, so the next hit keeps its snap. */
static const int RATIO[24] = { 43740, 46341, 49097, 52016, 55109, 58386, 61858, 65536, 69433, 73562, 77936, 82570,
                               87480, 92682, 98193, 104032, 110218, 116772, 123715, 131072, 138866, 147123, 155872,
                               165140 };   /* 2^(s / 12) in 65536ths, s from -7 to 16: the keys from f to e */
#define PS_LINE 2048
#define PS_WIN 1024
static short ps_line[2][PS_LINE];
static int ps_w, ps_ph, ps_wet;
static int gate_gain = 32767;
static volatile u32 st_calls, st_shut, st_pitched;   /* for the log */

void meat_gate(const Op1fBlock *now)
{
    if (now->bytes < 36u || now->frames != 64u || now->host != 1u)
        return;
    st_calls = st_calls + 1;
    const int st = banks[1].state;
    const int shut = gate_left[1] == 0 && enabled[1] && (st == PLAY || st == OVERDUB);
    const int tr = banks[1].transpose;
    const int pitched = enabled[1] && st == PLAY && banks[1].trig_keys != 0 && tr != 0 && tr >= -7 && tr <= 16;
    int *l = now->left, *rr = now->right;
    if (pitched || ps_wet > 0) {
        const int step = pitched ? 65536 - RATIO[tr + 7] : 0;
        if (pitched)
            st_pitched = st_pitched + 1;
        int w = ps_w, ph = ps_ph, wetg = ps_wet;
        short *const L0 = ps_line[0], *const L1 = ps_line[1];
        for (int i = 0; i < 64; ++i) {
            w = (w + 1) & (PS_LINE - 1);
            const int dl = l[i] >> 16, dr = rr[i] >> 16;
            L0[w] = (short)dl;
            L1[w] = (short)dr;
            ph += step;
            if (ph < 0)
                ph += PS_WIN << 16;
            else if (ph >= PS_WIN << 16)
                ph -= PS_WIN << 16;
            int d2 = ph + ((PS_WIN >> 1) << 16);
            if (d2 >= PS_WIN << 16)
                d2 -= PS_WIN << 16;
            /* the two taps: where they read (the same for both sides), how far between samples, how loud */
            const int i1 = ph >> 16, i2 = d2 >> 16, f1 = (ph >> 1) & 0x7fff, f2 = (d2 >> 1) & 0x7fff;
            const int a1 = (w - i1) & (PS_LINE - 1), b1 = (a1 - 1) & (PS_LINE - 1);
            const int a2 = (w - i2) & (PS_LINE - 1), b2 = (a2 - 1) & (PS_LINE - 1);
            int g1 = (i1 < (PS_WIN >> 1) ? i1 : PS_WIN - i1) << 6, g2 = 32768 - g1;
            g1 = g1 > 32767 ? 32767 : g1;
            g2 = g2 > 32767 ? 32767 : g2;
            wetg = pitched ? (wetg < 32767 - 512 ? wetg + 512 : 32767) : (wetg > 512 ? wetg - 512 : 0);
            int x1 = L0[a1] + (((L0[b1] - L0[a1]) * f1) >> 15), x2 = L0[a2] + (((L0[b2] - L0[a2]) * f2) >> 15);
            int y = dl + (((((x1 * g1 + x2 * g2) >> 15) - dl) * wetg) >> 15);
            l[i] = (y > 32767 ? 32767 : y < -32768 ? -32768 : y) << 16;
            x1 = L1[a1] + (((L1[b1] - L1[a1]) * f1) >> 15);
            x2 = L1[a2] + (((L1[b2] - L1[a2]) * f2) >> 15);
            y = dr + (((((x1 * g1 + x2 * g2) >> 15) - dr) * wetg) >> 15);
            rr[i] = (y > 32767 ? 32767 : y < -32768 ? -32768 : y) << 16;
        }
        ps_w = w;
        ps_ph = ph;
        ps_wet = wetg;
    } else {                                /* kept filled, so a key held picks up at once */
        for (int i = 0; i < 64; ++i) {
            ps_w = (ps_w + 1) & (PS_LINE - 1);
            ps_line[0][ps_w] = (short)(l[i] >> 16);
            ps_line[1][ps_w] = (short)(rr[i] >> 16);
        }
    }
    if (shut)
        st_shut = st_shut + 1;
    if (!shut && gate_gain >= 32767)
        return;
    for (int i = 0; i < 64; ++i) {
        if (shut)
            gate_gain = gate_gain > 745 ? gate_gain - 745 : 0;               /* about a millisecond down */
        else
            gate_gain = gate_gain < 32767 - 4096 ? gate_gain + 4096 : 32767;  /* eight samples up */
        l[i] = (l[i] >> 15) * gate_gain;
        rr[i] = (rr[i] >> 15) * gate_gain;
    }
}

/* ---------------------------------------------------------------- the keys: a queue from whatever thread to the tick */

static struct kev { unsigned char host, down, key, note, vel; } queue[QLEN];
static volatile u32 q_head, q_tail;
static volatile u32 n_rec[2], n_play[2], n_stop[2], n_clear[2], n_resync[2];
static u32 seen_rec[2], seen_play[2], seen_stop[2], seen_clear[2], seen_resync[2];
static volatile int on_page;                /* the sequencer screen shows meat (from shown) */
static volatile int page_host;
static volatile int cursor = -1;            /* the eraser's sixteenth, while shift is held on the page */
static volatile int aim;                    /* the eraser aimed at one part's cell: its box stays, white's press erases */
static volatile int frame_shift, key_shift; /* shift as the frame sees it, and as its key went down and up */
static volatile int st_sturn_n, st_sturn_last;   /* shifted turns seen, and the last one's amount (for the log) */

static void kev_copy(struct kev *to, const struct kev *from)   /* field by field: no memcpy in a pack */
{
    to->host = from->host;
    to->down = from->down;
    to->key = from->key;
    to->note = from->note;
    to->vel = from->vel;
}

static void push(struct kev e)
{
    const u32 was = op1f_mask();
    if (q_head - q_tail < QLEN) {
        kev_copy(&queue[q_head & (QLEN - 1)], &e);
        q_head = q_head + 1;
    }
    op1f_unmask(was);
}

static int pop_ev(struct kev *e)
{
    const u32 was = op1f_mask();
    int got = 0;
    if (q_tail != q_head) {
        kev_copy(e, &queue[q_tail & (QLEN - 1)]);
        q_tail = q_tail + 1;
        got = 1;
    }
    op1f_unmask(was);
    return got;
}

int meat_key(const Op1fKey *e)
{
    if (e->bytes < 32u || e->key < 0 || e->key > 23 || e->host > 1u)
        return 0;                           /* (out of the keyboard: the instrument's) */
    struct bank *b = &banks[e->host];
    const int k = e->key;
    if (!b->steps)
        return 0;                           /* not ready yet (before the first tick): the instrument's */
    /* on meat's page, shift and one of the eight white keys from the left: the sequence of that number, at the next
     * bar (the beat carries on); the same again while it waits: at once. No note played. */
    if (e->what == (u32)OP1F_DOWN && raw_last >= 0) {   /* learnt: the unit's number of this keyboard key */
        raw_key[raw_last] = (unsigned char)(k + 1);
        raw_last = -1;
    }
    if (e->what == (u32)OP1F_DOWN) {
        n_keydowns = n_keydowns + 1;
        if (e->shift || key_shift)
            n_shiftdowns = n_shiftdowns + 1;
        if (!on_page)
            n_offpage = n_offpage + 1;
    }
    if (e->what == (u32)OP1F_DOWN && on_page && (e->shift || key_shift) && WHITE8[k] >= 0) {
        n_asks = n_asks + 1;
        const int n = WHITE8[k];
        if (want[e->host] == n)
            want_now[e->host] = 1;
        else {
            want_now[e->host] = 0;
            want[e->host] = n;
        }
        seq_keys_down |= 1u << k;
        take_ver = take_ver + 1;
        return 1;
    }
    if (e->what != (u32)OP1F_DOWN && (seq_keys_down & (1u << k))) {
        seq_keys_down &= ~(1u << k);
        return 1;
    }
    if (e->what == (u32)OP1F_DOWN) {
        if (!on_page && enabled[e->host] && b->nhits > 0 && b->state != COUNTIN && b->state != OVERDUB) {
            /* off the page: the key plays the loop from the top, as the unit's own sequencers */
            struct kev t = { (unsigned char)e->host, 2, (unsigned char)k, (unsigned char)e->note, 0 };
            push(t);
            return 1;
        }
        if (b->live_note[k])
            op1f_note_off(&op1f_card_meat, b->live_note[k] - 1u, 0);
        b->live_note[k] = 0;
        gate_left[e->host] = -1;            /* a key played by hand: the drum heard whole */
        if (op1f_note_on(&op1f_card_meat, e->note, e->velocity ? e->velocity : 100u, 0))
            b->live_note[k] = (unsigned char)(e->note + 1u);
        struct kev t = { (unsigned char)e->host, 1, (unsigned char)k, (unsigned char)e->note,
                         (unsigned char)(e->velocity ? e->velocity : 100u) };
        push(t);
        return 1;
    }
    /* up */
    if (b->live_note[k]) {
        op1f_note_off(&op1f_card_meat, b->live_note[k] - 1u, 0);
        b->live_note[k] = 0;
    }
    struct kev t = { (unsigned char)e->host, 0, (unsigned char)k, 0, 0 };
    push(t);
    return 1;
}

void meat_run(unsigned host, unsigned how)
{
    if (host > 1u)
        return;
    if (how == (unsigned)OP1F_RUN_ON) {
        enabled[host] = 1;                  /* on again: it waits, stopped, for play or rec */
        return;
    }
    if (how == (unsigned)OP1F_RUN_STOP) {   /* off, another sequencer, another instrument: stopped (the base ends notes) */
        struct bank *b = &banks[host];
        enabled[host] = 0;
        gate_left[host] = -1;
        by_keys[host] = 0;
        b->state = STOPPED;
        for (int r = 0; r < ROWS; ++r)
            b->off_left[r] = 0;
        for (int k = 0; k < 32; ++k) {
            b->live_note[k] = 0;
            b->open_hit[k] = -1;
        }
        b->trig_keys = 0;
        for (int i = 0; i < NECHO; ++i)
            echoes[i].reps = 0;
    }
}

/* ---------------------------------------------------------------- the take, on the tick */

static int row_for(struct bank *b, int host, int key, int note)
{
    if (host == 1)
        return key < ROWS ? key : -1;
    for (int r = 0; r < b->nrows; ++r)
        if (b->row_note[r] == note)
            return r;
    if (b->nrows >= ROWS)
        return -1;
    const int r = b->nrows;
    b->row_note[r] = (unsigned char)note;
    part_plain(b, r);
    b->nrows = (unsigned char)(r + 1);
    return r;
}

/* A part new to a take that has others: it takes the swing and feel of the take, as the part with the most hits has
 * them, so it sits in the same groove. */
static void groove_like_the_rest(struct bank *b, int row)
{
    int count[ROWS];
    for (int r = 0; r < ROWS; ++r)
        count[r] = 0;
    for (int i = 0; i < b->nhits; ++i)
        if (b->hits[i].row < ROWS && b->hits[i].row != row)
            ++count[b->hits[i].row];
    int best = -1;
    for (int r = 0; r < ROWS; ++r)
        if (count[r] > 0 && (best < 0 || count[r] > count[best]))
            best = r;
    if (best < 0)
        return;
    if (b->swing[row] == 50)                /* (a swing the part already has, from the other sequences, stays) */
        b->swing[row] = b->swing[best];
    b->feel[row] = b->feel[best];
}

/* At most this many parts in a take: a key (drum) or note (synth) new to a take that has them all is heard, not
 * recorded. */
#define MAXPARTS 8
static int part_allowed(const struct bank *b, int host, int key, int note)
{
    int row = -1;
    if (host == 1)
        row = key;
    else
        for (int r = 0; r < b->nrows; ++r)
            if (b->row_note[r] == note)
                row = r;
    unsigned used = 0;
    int n = 0;
    for (int i = 0; i < b->nhits; ++i) {
        const int r = b->hits[i].row;
        if (r < ROWS && !((used >> r) & 1u)) {
            used |= 1u << r;
            ++n;
        }
    }
    if (row >= 0 && row < ROWS && ((used >> row) & 1u))
        return 1;                           /* a part already in the take */
    return n < MAXPARTS;
}

static void add_hit(struct bank *b, int host, struct kev e)
{
    if (b->nhits >= MAXHITS)
        return;
    if (!part_allowed(b, host, e.key, e.note))
        return;                             /* a ninth part: played, not kept */
    const int rows_were = b->nrows;
    const int row = row_for(b, host, e.key, e.note);
    if (row < 0)
        return;
    if (host == 1) {                        /* a drum key new to the take: its part starts plain, in the take's groove */
        int seen = 0;
        for (int i = 0; i < b->nhits; ++i)
            seen |= b->hits[i].row == row;
        if (!seen) {
            part_plain(b, row);
            groove_like_the_rest(b, row);
        }
    } else if (b->nrows != rows_were)       /* a synth note new to the take: the same */
        groove_like_the_rest(b, row);
    const int L = part_loop(b, row);
    int at = L == b->steps * STEP ? b->pos : b->ppos[row];
    at = at < 0 ? 0 : at >= L ? L - 1 : at;
    struct hit *h = &b->hits[b->nhits];
    h->pos = (short)at;
    h->gate = 6;
    h->row = (unsigned char)row;
    h->note = e.note;
    h->vel = e.vel;
    h->fresh = 1;                           /* not played back until its loop comes round */
    h->eff = (short)place(b, at, row);
    b->open_hit[e.key] = b->nhits;
    b->nhits = b->nhits + 1;
    take_ver = take_ver + 1;
}

/* A hit played in the count-in's last half beat: just early for the one, so it goes on the one, quantised like every
 * other (its swing and feel on top, as for every hit). */
static void add_hit_early(struct bank *b, int host, struct kev e, int early)
{
    (void)early;
    const int n = b->nhits;
    add_hit(b, host, e);
    if (b->nhits == n)
        return;
    struct hit *h = &b->hits[n];
    h->pos = 0;
    h->fresh = 0;                           /* heard at the one, as the loop starts */
    h->eff = (short)place(b, 0, h->row);
}

static void close_hit(struct bank *b, int key)
{
    const int i = b->open_hit[key];
    b->open_hit[key] = -1;
    if (i < 0 || i >= b->nhits)
        return;
    struct hit *h = &b->hits[i];
    const int L = part_loop(b, h->row);
    const int now = L == b->steps * STEP ? b->pos : b->ppos[h->row];
    int g = now - h->pos;
    while (g < 0)
        g += L;
    h->gate = (short)(g < 2 ? 2 : g > 32000 ? 32000 : g);
}

static void erase_cell(struct bank *b, int c)
{
    int m = 0;
    for (int i = 0; i < b->nhits; ++i) {
        const struct hit *h = &b->hits[i];
        int cell = -1;
        if (h->eff >= 0) {                  /* its own sixteenth, as the grid shows it (not where swing moves it) */
            cell = ((h->pos + STEP / 2) * 2731) >> 16;
            if (cell * STEP >= part_loop(b, h->row))
                cell = 0;
        }
        if (cell == c && (b->sel < 0 || h->row == b->sel))
            continue;
        b->hits[m++] = *h;
    }
    if (m != b->nhits) {
        b->nhits = m;
        for (int k = 0; k < 32; ++k)
            b->open_hit[k] = -1;
        if (m == 0)
            clear_bank(b);                  /* all erased: every part back to plain */
        take_ver = take_ver + 1;
    }
}

static void sync_parts(struct bank *b, int at)
{
    for (int r = 0; r < ROWS; ++r) {
        const int L = part_loop(b, r);
        int p = at;
        if (L <= BAR)                       /* (as the clock: the short ones start again at each bar's one) */
            while (p >= BAR)
                p -= BAR;
        while (p >= L)
            p -= L;
        b->ppos[r] = p;
    }
}

static void start_play(struct bank *b, int state)
{
    b->state = state;
    b->pos = -1;
    sync_parts(b, -1);
    for (int i = 0; i < b->nhits; ++i)
        b->hits[i].fresh = 0;
}

/* One hit played: its note (transposed, pitched, levelled), its length, its echoes. */
static void play_hit(struct bank *b, int host, const struct hit *h)
{
    if (b->mute[h->row])
        return;
    int note = h->note, vel = h->vel;
    if (host == 0) {
        note += b->pitch[h->row];
        if (b->trig_keys)
            note += b->transpose;
        while (note > 127)
            note -= 12;
        while (note < 0)
            note += 12;
    } else {
        vel = (vel * LVL_128[clampi(b->lvl[h->row], 0, LVL_MAX)]) >> 7;
        if (vel < 1)
            return;                         /* silent */
    }
    const int li = b->len[h->row];
    const int len = li ? LEN_P[li - LEN_MIN] : h->gate;
    if (host == 1) {                        /* the drum's gate: the newest hit decides */
        const int g = gate_left[1];
        if (!li) {
            gate_left[1] = -1;              /* a full hit: open, and kept open a sixteenth so its start rings */
            ring_hold = STEP;
        } else if (ring_hold == 0)
            gate_left[1] = g > len ? g : len;
    }
    note_start(b, h->row, note, vel, len);
    const int d = b->drrr[h->row];
    if (d > 0) {                            /* drrr: its echoes, in time, each softer */
        for (int j = 0; j < NECHO; ++j)
            if (echoes[j].reps == 0) {
                struct echo *x = &echoes[j];
                x->gap = DRRR_P[(d - 1) >> 2];
                x->left = x->gap;
                x->reps = ((d - 1) & 3) + 1;
                x->len = len < (x->gap * 7) >> 3 ? len : (x->gap * 7) >> 3;
                x->host = (unsigned char)host;
                x->row = h->row;
                x->note = (unsigned char)note;
                x->vel = (unsigned char)((vel * 179) >> 8);   /* 0.7 */
                break;
            }
    }
}

static int is_due(const struct bank *b, const struct hit *h, int now_main)
{
    if (h->eff < 0 || h->fresh)
        return 0;
    const int L = part_loop(b, h->row);
    const int now = L == b->steps * STEP ? now_main : b->ppos[h->row];
    return h->eff == now;
}

/* Another of the eight sequences in: the one playing put away, the new one taken out, carrying on as the old one was
 * going (playing, recording or stopped) from the same place in the bar. Its notes sounding let go first. */
static void switch_to(int host, int n)
{
    struct bank *b = &banks[host];
    const int state = b->state, pos = b->pos, transpose = b->transpose, trig = b->trig_keys;
    if (state == OVERDUB)
        for (int k = 0; k < 32; ++k)
            close_hit(b, k);
    release_all(b);
    signed char sw[ROWS];                   /* the swing goes with it: the same in every sequence */
    for (int r = 0; r < ROWS; ++r)
        sw[r] = b->swing[r];
    words_copy(&store[host][cur[host]], b, sizeof *b);
    if (b->nhits > 0)
        filled[host] = (unsigned char)(filled[host] | (1u << cur[host]));
    else
        filled[host] = (unsigned char)(filled[host] & ~(1u << cur[host]));
    words_copy(b, &store[host][n], sizeof *b);
    cur[host] = n;
    bank_ready(b);                          /* (a sequence never used: an empty one of two bars) */
    for (int r = 0; r < ROWS; ++r)
        b->swing[r] = sw[r];
    b->state = state == COUNTIN ? STOPPED : state;
    b->transpose = transpose;
    b->trig_keys = trig;
    for (int k = 0; k < 32; ++k) {
        b->live_note[k] = 0;
        b->open_hit[k] = -1;
    }
    for (int r = 0; r < ROWS; ++r)
        b->off_left[r] = 0;
    if (b->state == PLAY || b->state == OVERDUB) {
        int p = pos < 0 ? -1 : pos;         /* the same place in the bar, in the new one's loop */
        const int L = b->steps * STEP;
        while (p >= L)
            p -= L;
        b->pos = p;
        sync_parts(b, p < 0 ? 0 : p);
    } else
        b->pos = -1;
    place_all(b);
    n_switches = n_switches + 1;
    take_ver = take_ver + 1;
}

static volatile u32 ticks_seen[2];         /* the clock running: a sequence asked for waits for the bar; else at once */
void meat_tick(const Op1fTick *t)
{
    if (t->bytes < 32u || t->host > 1u)
        return;
    const int host = (int)t->host;
    struct bank *b = &banks[host];
    bank_ready(b);
    ticks_seen[host] = ticks_seen[host] + 1;

    /* the page's commands */
    enabled[host] = 1;                      /* ticks come only while it is on */
    if (seen_clear[host] != n_clear[host]) {    /* shift + stop */
        seen_clear[host] = n_clear[host];
        release_all(b);
        b->state = STOPPED;
        gate_left[host] = -1;
        clear_bank(b);
    }
    if (seen_stop[host] != n_stop[host]) {      /* stop */
        seen_stop[host] = n_stop[host];
        if (b->state != COUNTIN)
            for (int k = 0; k < 32; ++k)
                close_hit(b, k);
        b->state = STOPPED;
        by_keys[host] = 0;
        b->trig_keys = 0;
        gate_left[host] = -1;
        release_all(b);
    }
    if (seen_play[host] != n_play[host]) {      /* play: from the top */
        seen_play[host] = n_play[host];
        if ((b->state == STOPPED || b->state == PLAY) && b->nhits > 0) {
            release_all(b);
            by_keys[host] = 0;
            b->trig_keys = 0;
            start_play(b, PLAY);
        }
    }
    if (seen_rec[host] != n_rec[host]) {        /* rec: a bar's count-in, then recording; while playing, adding */
        seen_rec[host] = n_rec[host];
        switch (b->state) {
        case STOPPED:
            op1f_seq_restart(&op1f_card_meat);
            b->state = COUNTIN;
            cpos[host] = -1;
            b->pos = -1;
            break;
        case COUNTIN:
            b->state = STOPPED;
            break;
        case PLAY:
            b->state = OVERDUB;
            break;
        default:                            /* recording: stop adding, keep playing */
            b->state = PLAY;
            gate_left[host] = -1;
            for (int k = 0; k < 32; ++k)
                close_hit(b, k);
            break;
        }
    }
    if (seen_resync[host] != n_resync[host]) {
        seen_resync[host] = n_resync[host];
        sync_parts(b, b->pos);
        place_all(b);
    }

    /* the loop's length as set */
    {
        static int last_steps[2], last_ver[2];
        (void)last_ver;
        if (last_steps[host] != b->steps) {
            last_steps[host] = b->steps;
            const int L = b->steps * STEP;
            while (b->pos >= L)
                b->pos -= L;
            place_all(b);
        }
    }

    /* notes ending, echoes */
    for (int r = 0; r < ROWS; ++r)
        if (b->off_left[r] && --b->off_left[r] == 0)
            op1f_note_off(&op1f_card_meat, b->off_note[r], 0);
    for (int j = 0; j < NECHO; ++j) {
        struct echo *x = &echoes[j];
        if (!x->reps || x->host != host)
            continue;
        if (--x->left > 0)
            continue;
        x->left = x->gap;
        x->reps--;
        if (host == 1) {                    /* an echo is a hit to the gate too */
            const int g = gate_left[1];
            if (!b->len[x->row]) {
                gate_left[1] = -1;
                ring_hold = STEP;
            } else if (ring_hold == 0)
                gate_left[1] = g > x->len ? g : x->len;
        }
        note_start(b, x->row, x->note, x->vel, x->len);
        x->vel = (unsigned char)(x->vel * 179 >> 8 > 6 ? x->vel * 179 >> 8 : 6);
    }

    if (host == 1 && ring_hold > 0)
        ring_hold = ring_hold - 1;
    if (gate_left[host] > 0)               /* at 0 a shortened hit's length is up: the drum shut till the next hit */
        gate_left[host] = gate_left[host] - 1;

    /* the count-in: a bar of clicks, the one accented, then recording from the loop's start */
    if (b->state == COUNTIN) {
        const int c = ++cpos[host];
        if (c == 0 || c == PPQ || c == 2 * PPQ || c == 3 * PPQ)
            click(c == 0);
        if (c >= BAR)
            start_play(b, OVERDUB);         /* the loop's start: pos -1, so the clock below brings it to the one */
    }

    /* the clock */
    int wrapped = 0;
    if (b->state == PLAY || b->state == OVERDUB) {
        const int L = b->steps * STEP;
        if (++b->pos >= L) {
            b->pos = 0;
            wrapped = 1;
        }
        if (b->state == OVERDUB)            /* recording: the click on every beat, the bar's first louder */
            for (int q = 0; q < MAXSTEPS / 4; ++q)
                if (b->pos == q * PPQ) {
                    click((q & 3) == 0);
                    break;
                }
        /* the parts with loops of their own start again on the one: each bar's one for those no longer than a
         * bar, the loop's one for the longer; between, each runs its own way, so all stay in time */
        int bar_one = b->pos;
        while (bar_one >= BAR)
            bar_one -= BAR;
        bar_one = bar_one == 0;
        for (int r = 0; r < ROWS; ++r) {
            const int P = part_loop(b, r);
            if (P == L)
                continue;
            if (wrapped || (bar_one && P <= BAR)) {
                b->ppos[r] = 0;
                for (int i = 0; i < b->nhits; ++i)
                    if (b->hits[i].row == r)
                        b->hits[i].fresh = 0;
                continue;
            }
            if (++b->ppos[r] >= P) {
                b->ppos[r] = 0;
                for (int i = 0; i < b->nhits; ++i)
                    if (b->hits[i].row == r)
                        b->hits[i].fresh = 0;
            }
        }
        if (wrapped)
            for (int i = 0; i < b->nhits; ++i)
                if (part_loop(b, b->hits[i].row) == L)
                    b->hits[i].fresh = 0;
    }

    /* the keys waiting */
    struct kev e;
    while (pop_ev(&e)) {
        if (e.host != host)
            continue;
        struct bank *k = &banks[e.host];
        if (e.down == 2) {                  /* off the page: a key plays the loop from the top */
            if (!k->trig_keys && !(latch[host] && k->state == PLAY)) {   /* (latched and going: the key only moves it) */
                by_keys[host] = k->state != PLAY;
                release_all(k);
                start_play(k, PLAY);
            }
            k->trig_keys |= 1 << e.key;
            k->transpose = e.key - 7;       /* from c, as pattern */
            continue;
        }
        if (e.down == 0 && (k->trig_keys & (1 << e.key))) {
            k->trig_keys &= ~(1 << e.key);
            if (!k->trig_keys && by_keys[host] && k->state == PLAY && !latch[host]) {   /* let go: it stops, if a key started it (not latched) */
                k->state = STOPPED;
                release_all(k);
            }
            continue;
        }
        if (e.down == 1) {
            if (k->state == OVERDUB)
                add_hit(k, host, e);
            else if (k->state == COUNTIN && cpos[host] >= BAR - PPQ / 2)
                add_hit_early(k, host, e, BAR - cpos[host]);   /* just early for the one: on the one */
        } else
            close_hit(k, e.key);
    }


    /* another sequence asked for: at the bar's start (shift: at once), so the beat carries on */
    if (want[host] >= 0) {
        const int n = want[host];
        int go = !(b->state == PLAY || b->state == OVERDUB);
        if (!go && want_now[host]) {        /* "at once": on the next sixteenth, so it comes in on a step */
            int p = b->pos;
            while (p >= STEP)
                p -= STEP;
            go = p == 0;
        } else if (!go) {
            int p = b->pos;
            while (p >= BAR)
                p -= BAR;
            go = p == 0;
        }
        if (go) {
            want[host] = -1;
            want_now[host] = 0;
            if (n != cur[host])
                switch_to(host, n);
            b = &banks[host];
        }
    }

    /* what is due now */
    if (b->state != STOPPED)
        for (int i = 0; i < b->nhits; ++i)
            if (is_due(b, &b->hits[i], b->pos))
                play_hit(b, host, &b->hits[i]);
}

/* ---------------------------------------------------------------- the page: knobs and keys */

static volatile u32 shown_how;

void meat_shown(unsigned where, unsigned how)
{
    page_host = where > 1u ? 0 : (int)where;
    shown_how = how;
    on_page = (how & (u32)OP1F_SHOWN_UP) != 0u;
}

static volatile u32 st_erased, st_red_plain, st_red_shift, st_flags;   /* for the log */
static volatile u32 erase_turns;            /* the eraser turned: the frame keeps it alive a while after */

/* The eraser moved: each sixteenth it rolls onto erased at once, here (not left for the clock, which stops while the
 * instrument is not the one playing), the take held still for the moment it takes. */
static void erase_move(struct bank *b, int host, int cells)
{
    (void)host;
    int c = clampi(cursor, 0, b->steps - 1);
    const int to = clampi(c + cells, 0, b->steps - 1), dir = to > c ? 1 : -1;
    while (c != to) {
        c += dir;
        const u32 was = op1f_mask();
        erase_cell(b, c);
        op1f_unmask(was);
        st_erased = st_erased + 1;
    }
    cursor = c;
    erase_turns = erase_turns + 1;
}

static void parts_in_order(const struct bank *b, int host, int *out, int *n)
{
    u32 used = 0;
    for (int i = 0; i < b->nhits; ++i)
        used |= 1u << b->hits[i].row;
    *n = 0;
    if (host == 0) {
        for (int nt = 127; nt >= 0; --nt)
            for (int r = 0; r < b->nrows; ++r)
                if (((used >> r) & 1u) && b->row_note[r] == nt)
                    out[(*n)++] = r;
    } else
        for (int r = 0; r < ROWS; ++r)
            if ((used >> r) & 1u)
                out[(*n)++] = r;
}

static volatile int knob_acc[4];

/* The OS's key numbers, which the Field keeps from the OG: rec, play, stop (the sequencer key, 21, is the base's: it
 * turns meat off and on), and the knobs pressed. */
enum { K_REC = 33, K_PLAY = 34, K_STOP = 35, K_BLUE_PUSH = 61, K_RED_PUSH = 64 };

/* Red on "all": the loop longer or shorter, a sixteenth a click, from 1 to 64. */
static void loop_move(struct bank *b, int d)
{
    b->steps = clampi(b->steps + d, 1, MAXSTEPS);
}

/* Red with a part chosen: that part's own loop (polymeter), a sixteenth a step; all the way up, the whole loop. */
static void part_len_move(struct bank *b, int sel, int d)
{
    const int cur = b->plen[sel] > 0 && b->plen[sel] < b->steps ? b->plen[sel] : b->steps;
    const int nn = clampi(cur + d, 1, b->steps);
    b->plen[sel] = (unsigned char)(nn >= b->steps ? 0 : nn);
}

/* The page, as the OG's:
 *   rec          a bar's count-in with a click, then recording round the loop; while it plays, adding on top (rec
 *                again stops adding); in the count-in, rec again calls it off
 *   play         from the top when stopped; stops it while it runs        stop    stops     shift + stop  clears
 *   blue         the part           green   swing      white   feel       red   the loop's steps (a part: its own loop)
 *   shift +      blue the part's note length, green pitch (synth) or level (drum), white drrr, red the eraser
 *   blue push    mute               red push  the parts' loops back to the whole loop, all in line
 * Red moves the loops a sixteenth a click, all or one part. */
int meat_input(const Op1fInput *e)
{
    if (e->bytes < 36u)
        return 0;
    if (e->key == 38u && e->what != (u32)OP1F_TURN) {   /* shift: followed (its up handed here too), left to the unit */
        key_shift = e->what != (u32)OP1F_UP;
        return e->what == (u32)OP1F_UP ? 0 : OP1F_SEEN;
    }
    if (!e->mine)
        return 0;
    if (e->key >= 13u && e->key <= 53u && (e->key < 33u || e->key > 38u)) {   /* a keyboard key, by the unit's number */
        const unsigned rk = e->key;
        const u32 bit = 1u << (rk & 31u);
        const int hi = rk >= 32u;
        if (e->what == (u32)OP1F_DOWN)
            raw_last = (int)rk;
        const int k = raw_key[rk] ? raw_key[rk] - 1 : -1;
        if ((e->what == (u32)OP1F_DOWN_SHIFT || (e->what == (u32)OP1F_DOWN && (e->shift || key_shift))) && k >= 0
            && WHITE8[k] >= 0) {            /* shift + one of the eight: a sequence, before the unit takes the key */
            const int host = page_host, n = WHITE8[k];
            if (want[host] == n)
                want_now[host] = 1;
            else {
                want_now[host] = 0;
                want[host] = n;
            }
            raw_taken[hi] |= bit;
            take_ver = take_ver + 1;
            return 1;
        }
        if (e->what == (u32)OP1F_UP && (raw_taken[hi] & bit)) {
            raw_taken[hi] &= ~bit;
            return 1;
        }
    }
    if (e->what == (u32)OP1F_DOWN && keys_n < 8u && e->key != 38u && !(e->key >= 54u && e->key <= 64u)) {
        keys_seen[keys_n] = e->key;         /* (the log: which keys came, to check the numbering) */
        keys_n = keys_n + 1;
    }
    const int host = page_host;
    struct bank *b = &banks[host];
    if (!b->steps)
        return 0;
    if (e->what == (u32)OP1F_TURN) {
        unsigned knob = e->key;
        int shifted = e->shift || frame_shift || key_shift;   /* shift held, however the unit tells it */
        if (knob >= 4u && knob <= 7u) {     /* (as the OG: the knobs with shift held counted 4 to 7) */
            knob -= 4u;
            shifted = 1;
        } else if (knob > 3u)
            return 0;
        int d;
        if (shifted) {                      /* with shift the unit may count a click finely: each one a step */
            st_sturn_n = st_sturn_n + 1;
            st_sturn_last = e->turn;
            const int a = e->turn < 0 ? -e->turn : e->turn;
            d = a >= 2048 ? e->turn >> 10 : e->turn > 0 ? 1 : e->turn < 0 ? -1 : 0;
            knob_acc[knob] = 0;
        } else {                            /* a step a click (1024): red's loops a sixteenth a click */
            knob_acc[knob] += e->turn;
            d = knob_acc[knob] >> 10;
            knob_acc[knob] -= d << 10;
        }
        if (knob == 3u) {                   /* (for the log: how red's turns came) */
            st_flags = (e->shift ? 1u : 0u) | (frame_shift ? 2u : 0u) | (key_shift ? 4u : 0u) | (e->key > 3u ? 8u : 0u);
            if (shifted)
                st_red_shift = st_red_shift + 1;
            else
                st_red_plain = st_red_plain + 1;
        }
        if (!d)
            return 1;
        const int sel = b->sel;
        if (!shifted && !aim)
            cursor = -1;                    /* a plain turn: the eraser put away (an aimed one stays) */
        if (shifted) {
            if (knob == 3u) {             /* the eraser: a sixteenth a click */
                if (cursor < 0)
                    cursor = 0;
                if (sel >= 0) {             /* a part chosen: aimed, erasing nothing; white's press erases */
                    cursor = clampi(cursor + d, 0, b->steps - 1);
                    aim = 1;
                    erase_turns = erase_turns + 1;
                } else {
                    aim = 0;
                    erase_move(b, host, d);   /* all: sweeps, every sixteenth it rolls onto */
                }
                return 1;
            }
            for (int r = 0; r < ROWS; ++r) {
                if (sel >= 0 && r != sel)
                    continue;
                if (knob == 0u)
                    b->len[r] = (signed char)clampi(b->len[r] + d, LEN_MIN, LEN_MAX);
                else if (knob == 1u) {
                    if (host == 0)
                        b->pitch[r] = (signed char)clampi(b->pitch[r] + d, -24, 24);
                    else
                        b->lvl[r] = (signed char)clampi(b->lvl[r] - d, 0, LVL_MAX);   /* right: louder */
                } else
                    b->drrr[r] = (signed char)clampi(b->drrr[r] + d, 0, 16);
            }
            take_ver = take_ver + 1;
            return 1;
        }
        if (knob == 0u) {                 /* blue: the part: all, then the rows top down */
            int list[ROWS + 1], n = 0;
            parts_in_order(b, host, list + 1, &n);
            list[0] = -1;
            ++n;
            int at = 0;
            for (int i = 0; i < n; ++i)
                if (list[i] == sel)
                    at = i;
            b->sel = list[clampi(at + d, 0, n - 1)];
            if (b->sel < 0) {               /* back to all: the aimed eraser put away */
                aim = 0;
                cursor = -1;
            }
        } else if (knob == 3u) {
            if (sel >= 0)
                part_len_move(b, sel, d);
            else
                loop_move(b, d);
        } else {
            for (int r = 0; r < ROWS; ++r) {
                if (sel >= 0 && r != sel)
                    continue;
                if (knob == 1u)
                    b->swing[r] = (signed char)clampi(b->swing[r] + d, 50, 75);
                else
                    b->feel[r] = (signed char)clampi(b->feel[r] + d * 5, -100, 100);
            }
        }
        place_all(b);
        return 1;
    }
    const int down = e->what == (u32)OP1F_DOWN || e->what == (u32)OP1F_DOWN_SHIFT;
    const int shift = e->what == (u32)OP1F_DOWN_SHIFT || e->shift || key_shift;
    if (e->key >= 6u && e->key <= 9u) {      /* the keys 1 to 4 under the screen: with the sequencer on, the sequences */
        static unsigned t_taken;            /* (those taken down: their ups taken too) */
        const unsigned bit = 1u << (e->key - 6u);
        if (e->what == (u32)OP1F_DOWN && enabled[host]) {
            n_asks = n_asks + 1;
            t_taken |= bit;
            want_now[host] = 1;             /* on the next sixteenth, carrying on from the same place in the bar */
            want[host] = (int)e->key - 6;
            take_ver = take_ver + 1;
            return 1;
        }
        if (e->what == (u32)OP1F_UP && (t_taken & bit)) {
            t_taken &= ~bit;
            return 1;
        }
    }
    if (e->key == 63u && aim && b->sel >= 0 && cursor >= 0) {   /* white pressed, the eraser aimed: that one note */
        if (down) {
            const int r = b->sel;
            const u32 was = op1f_mask();
            erase_cell(b, clampi(cursor, 0, b->steps - 1));
            op1f_unmask(was);
            int left = 0;
            for (int i = 0; i < b->nhits; ++i)
                left |= b->hits[i].row == r;
            if (!left) {                    /* the part's last note gone: back to all */
                b->sel = -1;
                aim = 0;
                cursor = -1;
            }
            erase_turns = erase_turns + 1;
        }
        return 1;
    }
    if (e->key == 62u && !(shift || frame_shift)) {   /* the yellow knob pressed: latch on or off */
        if (down) {
            latch[host] = !latch[host];
            if (!latch[host] && !b->trig_keys && by_keys[host] && b->state == PLAY)
                n_stop[host] = n_stop[host] + 1;   /* off again with no key held: the loop a key started stops */
            take_ver = take_ver + 1;
        }
        return 1;
    }
    if (e->key >= 61u && e->key <= 64u && (shift || frame_shift)) {   /* shift + a knob pressed: blue, green, white, red the sequences 1 to 4 */
        if (down) {
            const int n = (int)e->key - 61;
            n_asks = n_asks + 1;
            want_now[host] = 1;             /* on the next sixteenth, carrying on from the same place in the bar */
            want[host] = n;
            take_ver = take_ver + 1;
        }
        return 1;
    }
    switch (e->key) {
    case K_REC:
        if (down && enabled[host])          /* off: rec does nothing until the sequencer key turns meat on */
            n_rec[host] = n_rec[host] + 1;
        return 1;
    case K_PLAY:                            /* play: starts it when stopped, stops it while it runs */
        if (down && enabled[host]) {
            if (b->state == STOPPED)
                n_play[host] = n_play[host] + 1;
            else
                n_stop[host] = n_stop[host] + 1;
        }
        return 1;
    case K_STOP:                            /* stop; shift + stop clears */
        if (down) {
            if (shift)
                n_clear[host] = n_clear[host] + 1;
            else
                n_stop[host] = n_stop[host] + 1;
        }
        return 1;
    case K_BLUE_PUSH:                       /* mute the chosen part, or unmute it; on "all", all of them */
        if (down) {
            if (b->sel >= 0)
                b->mute[b->sel] = (unsigned char)!b->mute[b->sel];
            else {
                int any = 0;
                for (int r = 0; r < ROWS; ++r)
                    any |= b->mute[r];
                for (int r = 0; r < ROWS; ++r)
                    b->mute[r] = (unsigned char)!any;   /* some muted: all back; none: all muted */
            }
            take_ver = take_ver + 1;
        }
        return 1;
    case K_RED_PUSH:                        /* the bars reset: the chosen part (all: every part) back to the whole
                                             * loop, every part back in line */
        if (down) {
            for (int r = 0; r < ROWS; ++r)  /* every part, whichever is chosen: all back to the whole loop */
                b->plen[r] = 0;
            n_resync[host] = n_resync[host] + 1;
        }
        return 1;
    default:
        return 0;
    }
}

/* ---------------------------------------------------------------- the page: drawing */

/* the Field's look: its palette, soft line art, Inter (fieldlook.h) */
#include "fieldlook.h"

/* A small word leaning right: each row of each letter moved right by how far it is above the baseline, the top lean
 * pixels over (16 at 45 degrees: the small face is 16 high). Centred on mid, the lean shared either side. */
static void text_lean(void *c, int mid, int y, const char *t, unsigned col, int lean)
{
    int x = mid - (fl_text_width(FF_S, t) >> 1) - (lean >> 1);
    for (; *t; ++t) {
        const unsigned ch = (unsigned char)*t;
        if (ch < 0x20u || ch > 0x7eu)
            continue;
        const struct ff_glyph *q = &FF_S[ch - 0x20u];
        for (int r = 0; r < q->h; ++r) {
            const int yy = q->dy + r;       /* from the top; the baseline at 16 */
            const int s = (lean * (16 - yy)) >> 4;
            op1f_paint_mask(c, x + q->dx + s, y + yy, q->w, 1, FF_S_PIX + q->off + r * q->w, q->w, col);
        }
        x += q->adv;
    }
}

static void number(char *out, int n)        /* 0 .. 99 */
{
    int tens = 0;
    while (n >= 10) {
        n -= 10;
        ++tens;
    }
    int w = 0;
    if (tens)
        out[w++] = (char)('0' + tens);
    out[w++] = (char)('0' + n);
    out[w] = 0;
}

/* The take as the Field would draw it: each part a dark lane, its hits soft light pills on it (dark when muted); the
 * sixteenths as dots along the top, the beats brighter, faint guides down through the lanes at the beats; the
 * playhead a fine red line. A part chosen: a blue frame round its lane. A part with its own loop: its lane ends there,
 * a blue frame round what is left, its own blue playhead. The eraser: a red frame on its sixteenth. Along the
 * bottom the four knobs' words in their colours. */
/* ---------------------------------------------------------------- the held picture's playheads */
#define HKEY 11
#define MAIN_W 7
#define MAIN_H 150
#define PART_W 5
#define PART_H 26
struct heads { int main_x, nparts; short px[ROWS], py[ROWS]; };
struct heldrec {                            /* what each of the display's two pictures holds */
    int valid;
    u32 key[HKEY];                          /* what it was drawn whole for */
    int main_on, main_x, main_y, main_h;    /* the red playhead in it, and what lies under it */
    unsigned short main_under[MAIN_W * MAIN_H];
    int nparts, part_h;
    short px[ROWS], py[ROWS];               /* the parts' own playheads in it, and what lies under each */
    unsigned short part_under[ROWS][PART_W * PART_H];
};
static struct heldrec hrec[2];
static volatile u32 st_full, st_held;       /* frames drawn whole, frames kept (only the playheads moved) */

/* The playheads moved (or the picture was drawn whole): what lay under the old ones put back, the last drawn first,
 * then the new ones drawn, what lies under each kept first. Nothing when none moved. */
static void playheads(void *c, struct heldrec *hr, int full, const struct heads *now, int gy0, int gyb, int rowh)
{
    int moved = full || hr->nparts != now->nparts || (hr->main_on ? hr->main_x : -1) != now->main_x;
    for (int i = 0; i < now->nparts && !moved; ++i)
        moved = hr->px[i] != now->px[i] || hr->py[i] != now->py[i];
    if (!moved)
        return;
    if (!full) {
        if (hr->main_on)
            op1f_paint_block(c, hr->main_x - 3, hr->main_y, MAIN_W, hr->main_h, hr->main_under, MAIN_W, -1);
        for (int i = hr->nparts - 1; i >= 0; --i)
            op1f_paint_block(c, hr->px[i] - 2, hr->py[i], PART_W, hr->part_h, hr->part_under[i], PART_W, -1);
    }
    const int ph = rowh < PART_H ? rowh : PART_H;
    hr->part_h = ph;
    hr->nparts = now->nparts;
    if (now->nparts) {
        for (int i = 0; i < now->nparts; ++i) {
            hr->px[i] = now->px[i];
            hr->py[i] = now->py[i];
            op1f_paint_copy(c, now->px[i] - 2, now->py[i], PART_W, ph, hr->part_under[i], PART_W);
        }
        fl_begin(FL_BLUE);
        for (int i = 0; i < now->nparts; ++i)
            fl_seg(Q(now->px[i]), Q(now->py[i] + 3), Q(now->px[i]), Q(now->py[i] + rowh - 3), 24);
        fl_end(c);
    }
    hr->main_on = now->main_x >= 0;
    if (hr->main_on) {
        int y0 = gy0 - 19, h = gyb + 7 - y0;
        h = h > MAIN_H ? MAIN_H : h;
        hr->main_x = now->main_x;
        hr->main_y = y0;
        hr->main_h = h;
        op1f_paint_copy(c, now->main_x - 3, y0, MAIN_W, h, hr->main_under, MAIN_W);
        fl_begin(FL_RED);
        fl_seg(Q(now->main_x), Q(gy0 - 16), Q(now->main_x), Q(gyb + 4), 24);
        fl_disc(Q(now->main_x), Q(gy0 - 16), 40);
        fl_end(c);
    }
}

static void paint(void *c, const Op1fFrame *f)
{
    fl_use(c);
    const int host = page_host;
    const struct bank *b = &banks[host];
    if (!b->steps)
        return;
    const int steps = b->steps, L = steps * STEP;
    const int gx0 = 24, gx1 = 456, top = 46, gy1 = 166;
    int order[ROWS], rows = 0, row_of[ROWS];
    parts_in_order(b, host, order, &rows);
    for (int r = 0; r < ROWS; ++r)
        row_of[r] = -1;
    for (int i = 0; i < rows; ++i)
        row_of[order[i]] = i;
    int rowh = 22;
    {   /* the lanes' height: the grid's height shared, no taller than 22 */
        int h = gy1 - top, n = rows > 0 ? rows : 1, q = 0;
        while (h >= n) {
            h -= n;
            ++q;
        }
        rowh = q > 24 ? 24 : q < 4 ? 4 : q;
    }
    const int nrows = rows > 0 ? rows : 1;
    const int gy0 = top + 6 + ((gy1 - top - rowh * nrows) >> 1), gyb = gy0 + rowh * nrows;   /* the lanes, centred */
    static int w256[MAXSTEPS + 1];          /* a sixteenth's width, in 256ths of a pixel, for each length */
    if (w256[1] == 0)
        for (int s = 1; s <= MAXSTEPS; ++s)
            w256[s] = (int)fl_udiv((unsigned)((gx1 - gx0) << 8), (unsigned)s);
    const int cw = w256[steps];
    const int cwp = (cw * 2731) >> 16;      /* a pulse, x 256 (cw / 24) */
#define XAT(p) (gx0 + (((p) * cwp) >> 8))
    const int cellw = cw >> 8;
    const int pad = cellw > 6 ? 2 : 1;

    /* The page holds its picture (op1f_page_hold): drawn whole only when anything on it but the playheads changed, or
     * when the base drew the page afresh; otherwise only the playheads are moved (see playheads()). */
    const unsigned held = op1f_frame_held(f), pc = op1f_frame_picture(f) & 1u;
    struct heldrec *hr = &hrec[pc];
    int cd = -1;
    if (b->state == COUNTIN) {
        int cp = cpos[host] < 0 ? 0 : cpos[host];
        cd = 0;
        while (cp >= PPQ && cd < 3) {
            cp -= PPQ;
            ++cd;
        }
    }
    const u32 key[HKEY] = { take_ver, (u32)host, (u32)(b->sel + 1), (u32)steps, (u32)b->state, f->shift ? 1u : 0u,
                            (u32)(cursor + 1), (u32)(cd + 1), shown_how, (u32)b->nhits,
                            (u32)(cur[host] + 1) | ((u32)(want[host] + 1) << 8) };
    int full = !held || !hr->valid;
    for (int i = 0; i < HKEY && !full; ++i)
        full = hr->key[i] != key[i];
    if (full) {
    st_full = st_full + 1;
    if (held)
        op1f_paint_box(c, 0, 0, 480, 224, 0);   /* the kept picture wiped: all of it drawn again */
    /* the sixteenths: dots along the top, the beats brighter; faint guides at the beats */
    for (int s = 0; s < steps; ++s)
        if ((s & 3) == 0 && s && rows > 0)
            op1f_paint_box(c, gx0 + ((s * cw) >> 8), gy0, 1, gyb - gy0, FL_DIM);
    fl_begin(FL_DARK);
    for (int s = 0; s < steps; ++s)
        if (s & 3)
            fl_disc(Q(gx0) + ((Q(s) * cw + Q(1) * (cw >> 1)) >> 8), Q(gy0 - 10), 14);
    fl_end(c);
    fl_begin(FL_GREY);
    for (int s = 0; s < steps; s += 4)
        fl_disc(Q(gx0) + ((Q(s) * cw + Q(1) * (cw >> 1)) >> 8), Q(gy0 - 10), 24);
    fl_end(c);

    /* the lanes */
    fl_begin(FL_DIM);
    for (int r = 0; r < ROWS; ++r) {
        const int i = row_of[r];
        if (i < 0)
            continue;
        const int P = part_loop(b, r);
        const int xe = P >= L ? gx1 : XAT(P);
        fl_pill(gx0, gy0 + i * rowh + 2, xe - gx0, rowh - 4);
    }
    fl_end(c);

    /* the hits */
    for (int pass = 0; pass < 2; ++pass) {
        fl_begin(pass ? FL_DARK : FL_LIGHT);
        for (int k = 0; k < b->nhits; ++k) {
            const struct hit *h = &b->hits[k];
            const int r = row_of[h->row];
            if (r < 0 || h->eff < 0 || (b->mute[h->row] != 0) != (pass != 0))
                continue;
            int w = cellw - pad * 2;
            const int hh = rowh - 8 < 2 ? 2 : rowh - 8;
            w = w < hh ? hh : w;
            if (fl_count >= FL_PRIMS - 1)
                fl_end(c);
            /* drawn on its own sixteenth, as quantised: swing and feel move where it plays, not where it shows, so
             * a hit pushed late (or early, round the loop's end) never sits off the grid */
            int n = ((h->pos + STEP / 2) * 2731) >> 16;
            if (n * STEP >= part_loop(b, h->row))
                n = 0;                      /* played early for the one: shown on the one */
            fl_pill(XAT(n * STEP) + pad, gy0 + r * rowh + 4, w, hh);
        }
        fl_end(c);
    }

    /* polymeter: a shortened part's own loop framed in blue, its own playhead */
    fl_begin(FL_BLUE);
    for (int r = 0; r < ROWS; ++r) {
        const int i = row_of[r];
        if (i < 0)
            continue;
        const int P = part_loop(b, r);
        if (P >= L)
            continue;
        const int rr = (rowh - 2) >> 1 > 6 ? 6 : (rowh - 2) >> 1;
        fl_rrect(gx0 - 2, gy0 + i * rowh + 1, XAT(P) + 2, gy0 + (i + 1) * rowh - 1, rr, 24);
    }
    fl_end(c);

    /* the part chosen, or all of them: a blue frame */
    fl_begin(FL_BLUE);
    if (b->sel >= 0 && row_of[b->sel] >= 0) {
        const int i = row_of[b->sel];
        fl_rrect(gx0 - 6, gy0 + i * rowh - 2, gx1 + 6, gy0 + (i + 1) * rowh + 2, 7, Q(2));
    } else if (rows > 0)
        fl_rrect(gx0 - 6, gy0 - 4, gx1 + 6, gyb + 4, 8, Q(2));
    fl_end(c);

    /* the eraser */
    if (cursor >= 0) {
        const int cx0 = gx0 + ((clampi(cursor, 0, steps - 1) * cw) >> 8);
        int ey0 = gy0 - 4, ey1 = gyb + 4;
        if (b->sel >= 0 && row_of[b->sel] >= 0) {
            ey0 = gy0 + row_of[b->sel] * rowh;
            ey1 = ey0 + rowh;
        }
        fl_begin(FL_RED);
        fl_rrect(cx0 - 1, ey0, cx0 + cellw + 1, ey1, cellw > 8 ? 4 : 2, Q(2));
        fl_end(c);
    }
    if (b->state == COUNTIN) {              /* the count-in: 4 3 2 1, large, in red */
        const char num[2] = { (char)('4' - cd), 0 };
        op1f_paint_box(c, 200, 58, 80, 84, FL_INK);
        fl_large_centred(c, 240, 62, num, FL_RED);
    } else if (b->nhits == 0)
        fl_small_centred(c, 240, 98, b->state == OVERDUB ? "play your part" : "press rec", FL_GREY);

    /* the top: which instrument, and the transport */
    FL_SMALL(c, 22, 10, "MEAT", FL_GREY);
    if (latch[host])
        FL_SMALL(c, 84, 10, "latch", FL_OCHRE);
    {
        const int sx = 404;
        if (b->state == OVERDUB || b->state == COUNTIN) {
            fl_begin(FL_RED);
            fl_disc(Q(sx), Q(19), Q(5));
            fl_end(c);
            FL_SMALL(c, sx + 12, 10, "rec", FL_RED);
        } else if (b->state == PLAY) {
            fl_begin(FL_LIGHT);
            for (int j = 0; j <= 8; ++j) {              /* a filled triangle, column by column */
                const int hh = ((8 - j) * 80) >> 3;     /* sixteenths: 5 px at its back, 0 at its point */
                fl_seg(Q(sx - 4 + j), Q(19) - hh, Q(sx - 4 + j), Q(19) + hh, 20);
            }
            fl_end(c);
            FL_SMALL(c, sx + 12, 10, "play", FL_LIGHT);
        } else {
            op1f_paint_box(c, sx - 4, 15, 9, 9, FL_GREY);
            FL_SMALL(c, sx + 12, 10, "stop", FL_GREY);
        }
    }

    /* the eight sequences (the keys 1 to 8): the one playing light, one asked for ochre, those holding something grey */
    {
        const int w0 = want[host];
        const unsigned fl = (unsigned)filled[host] | (b->nhits > 0 ? 1u << cur[host] : 0u);
        for (int i = 0; i < NUSED; ++i) {
            /* each in its knob's colour: playing, tall; asked for, light and tall; holding something grey */
            const unsigned col = i == cur[host] ? FL_KNOB[i] : i == w0 ? FL_LIGHT : ((fl >> i) & 1u) ? FL_GREY : FL_DARK;
            op1f_paint_box(c, 182 + i * 15, 16, 11, i == cur[host] || i == w0 ? 8 : 6, col);
        }
    }

    /* the labels: words in the knobs' colours */
    const int sh = f->shift != 0;
    const int pk = b->sel >= 0 ? b->sel : rows > 0 ? order[0] : 0;
    static char w0[12], w3[4];
    const char *lab[4];
    if (!sh) {
        lab[0] = b->sel < 0 ? "all" : "part";
        lab[1] = "swing";
        lab[2] = b->feel[pk] < 0 ? "uptight" : b->feel[pk] > 0 ? "lazy" : "on beat";
        number(w3, b->sel >= 0 && b->plen[pk] > 0 && b->plen[pk] < steps ? b->plen[pk] : steps);
        lab[3] = w3;
    } else {
        lab[0] = LEN_WORD[clampi(b->len[pk], LEN_MIN, LEN_MAX) - LEN_MIN];
        if (host == 0) {
            static const char *const NAMES[12] = { "c", "c#", "d", "d#", "e", "f", "f#", "g", "g#", "a", "a#", "b" };
            int nt = (rows ? b->row_note[pk] : 60) + b->pitch[pk];
            while (nt >= 12)
                nt -= 12;
            while (nt < 0)
                nt += 12;
            const char *nm = NAMES[nt];    /* just the letter, as it plays now */
            int w = 0;
            while (*nm)
                w0[w++] = *nm++;
            w0[w] = 0;
            lab[1] = w0;
        } else
            lab[1] = LVL_WORD[clampi(b->lvl[pk], 0, LVL_MAX)];
        {
            static char dw[16];
            static const char *const DIVW[4] = { "4th", "8th", "16th", "32nd" };
            const int g = b->drrr[pk];
            int w = 0;
            const char *o = g == 0 ? "drrr off" : DIVW[(g - 1) >> 2];
            while (*o)
                dw[w++] = *o++;
            if (g > 0) {
                dw[w++] = ' ';
                dw[w++] = 'd';
                for (int i = 0; i < ((g - 1) & 3) + 1; ++i)
                    dw[w++] = 'r';
            }
            dw[w] = 0;
            lab[2] = dw;
        }
        lab[3] = "erase";
    }
    for (int i = 0; i < 4; ++i) {
        if (i == 1 && !sh)                  /* swing leans right the more the part swings: 45 degrees at 75% */
            text_lean(c, 60 + 120, 188, lab[1], FL_KNOB[1], ((clampi(b->swing[pk], 50, 75) - 50) * 655) >> 10);
        else
            fl_small_centred(c, 60 + i * 120, 188, lab[i], FL_KNOB[i]);
    }
    if (shown_how & (u32)OP1F_SHOWN_OFF)
        fl_small_centred(c, 240, 10, "seq off", FL_GREY);
    for (int i = 0; i < HKEY; ++i)
        hr->key[i] = key[i];
    hr->valid = 1;
    hr->main_on = 0;                        /* (nothing of the playheads in it yet) */
    hr->nparts = 0;
    } else
        st_held = st_held + 1;              /* (kept: only the playheads, below) */

    /* the playheads: where they are now */
    struct heads now_h;
    now_h.main_x = b->state != STOPPED && b->state != COUNTIN && b->pos >= 0 ? XAT(b->pos) : -1;
    now_h.nparts = 0;
    if (b->state == PLAY || b->state == OVERDUB)
        for (int r = 0; r < ROWS; ++r) {
            const int i = row_of[r];
            if (i < 0 || part_loop(b, r) >= L)
                continue;
            now_h.px[now_h.nparts] = (short)XAT(b->ppos[r] < 0 ? 0 : b->ppos[r]);
            now_h.py[now_h.nparts] = (short)(gy0 + i * rowh);
            ++now_h.nparts;
        }
    playheads(c, hr, full, &now_h, gy0, gyb, rowh);
}

/* ---------------------------------------------------------------- kept on the unit */

#define SAVE_MAGIC 0x4D454154u              /* "MEAT" */
#define SAVE_VERSION 2u                     /* 2: the eight sequences of each (1: one) */
static const char SAVED[] = "meat.bin";
static struct {
    u32 magic, version, size;
    int cur[2];
    struct bank banks[2][NSEQ];
} file __attribute__((aligned(4)));
static int loaded;

static void copy_words(void *to, const void *from, unsigned bytes)   /* no memcpy in a pack: word by word */
{
    u32 *t = (u32 *)to;
    const u32 *f = (const u32 *)from;
    for (unsigned i = 0; i < (bytes >> 2); ++i)
        t[i] = f[i];
}
static u32 seen_ver, quiet_since;
static int dirty;

static void tidy(struct bank *b)            /* a sequence read back: its own numbers in range, nothing playing */
{
    b->nhits = clampi(b->nhits, 0, MAXHITS);
    b->nrows = (unsigned char)clampi(b->nrows, 0, ROWS);
    if (b->steps)
        b->steps = clampi(b->steps, 1, MAXSTEPS);
    b->sel = -1;
    b->state = STOPPED;
    b->pos = -1;
    b->trig_keys = 0;
    for (int r = 0; r < ROWS; ++r)
        b->off_left[r] = 0;
    for (int k = 0; k < 32; ++k) {
        b->live_note[k] = 0;
        b->open_hit[k] = -1;
    }
    for (int i = 0; i < b->nhits; ++i) {
        struct hit *t = &b->hits[i];
        t->row = (unsigned char)clampi(t->row, 0, ROWS - 1);
        t->fresh = 0;
    }
    if (b->steps)
        place_all(b);
}

static void load(void)
{
    const int got = op1f_read(&op1f_card_meat, 0, SAVED, &file, sizeof file);
    if (got < 12 || file.magic != SAVE_MAGIC || file.size != sizeof(struct bank))
        return;
    if (file.version == 1u && got == (int)(12 + 2 * sizeof(struct bank))) {   /* meat 1: one sequence each, now the first */
        const struct bank *old = (const struct bank *)&file.cur[0];
        for (int h = 0; h < 2; ++h) {
            words_copy(&banks[h], &old[h], sizeof(struct bank));
            tidy(&banks[h]);
            cur[h] = 0;
            filled[h] = banks[h].nhits > 0 ? 1u : 0u;
        }
        return;
    }
    if (file.version != SAVE_VERSION || got != (int)sizeof file)
        return;
    for (int h = 0; h < 2; ++h) {
        cur[h] = clampi(file.cur[h], 0, NUSED - 1);
        filled[h] = 0;
        for (int n = 0; n < NSEQ; ++n) {
            struct bank *b = n == cur[h] ? &banks[h] : &store[h][n];
            words_copy(b, &file.banks[h][n], sizeof(struct bank));
            tidy(b);
            if (b->nhits > 0)
                filled[h] = (unsigned char)(filled[h] | (1u << n));
        }
    }
}

static void save(void)
{
    file.magic = SAVE_MAGIC;
    file.version = SAVE_VERSION;
    file.size = sizeof(struct bank);
    for (int h = 0; h < 2; ++h) {
        file.cur[h] = cur[h];
        for (int n = 0; n < NSEQ; ++n)
            copy_words(&file.banks[h][n], n == cur[h] ? &banks[h] : &store[h][n], sizeof(struct bank));
    }
    op1f_write(&op1f_card_meat, 0, SAVED, &file, sizeof file);   /* (written whole, then renamed over: never half) */
}

/* A line in the unit's log every 5 s while anything moved: whether the drum's stage runs, how often its gate shut, the
 * shortened notes played, the notes the unit refused, the blocks pitched by a held key. */
static u32 log_at, log_calls;
static volatile unsigned hold_mark;
static unsigned keys_logged;
static void log_now(u32 ms)
{
    if (ms - log_at < 5000u)
        return;
    log_at = ms;
    if (keys_n != keys_logged) {            /* (the keys that came to meat's page and that it does not use) */
        keys_logged = keys_n;
        unsigned wk[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };   /* the unit's numbers of the eight white keys, as learnt */
        for (unsigned rk = 0; rk < 64u; ++rk)
            if (raw_key[rk] && WHITE8[raw_key[rk] - 1] >= 0)
                wk[WHITE8[raw_key[rk] - 1]] = rk;
        op1f_log(3, "op1f/meat.cpp", 1, "meat: keys seen on the page: %u %u %u %u %u %u %u %u; the white keys 1-8 are %u %u %u %u "
                 "%u %u %u %u; sequences synth %d drum %d; keyboard downs %u, with shift %u, off the page %u, asks %u, switches %u", keys_seen[0], keys_seen[1], keys_seen[2], keys_seen[3],
                 keys_seen[4], keys_seen[5], keys_seen[6], keys_seen[7], wk[0], wk[1], wk[2], wk[3], wk[4], wk[5], wk[6],
                 wk[7], cur[0] + 1, cur[1] + 1, n_keydowns, n_shiftdowns, n_offpage, n_asks, n_switches);
    }
    if (st_calls == log_calls && !st_short && !st_sturn_n && !st_red_plain)
        return;
    log_calls = st_calls;
    op1f_log(3, "op1f/meat.cpp", 1, "drum stage %u calls, gate shut %u blocks, %u shortened notes, %u refused, %u pitched, "
             "%d shifted turns (last %d); red %u plain %u shifted (last flags %u), %u erased, %u full draws, %u held",
             (unsigned)st_calls, (unsigned)st_shut, (unsigned)st_short, (unsigned)st_refused, (unsigned)st_pitched,
             st_sturn_n, st_sturn_last, (unsigned)st_red_plain, (unsigned)st_red_shift, (unsigned)st_flags,
             (unsigned)st_erased, (unsigned)st_full, (unsigned)st_held);
}

void meat_frame(const Op1fFrame *now)
{
    if (now->bytes < 40u)
        return;
    if (!loaded) {
        loaded = 1;
        for (int h = 0; h < 2; ++h)
            bank_ready(&banks[h]);
        load();
        seen_ver = take_ver;
        hold_mark = op1f_hold_1;            /* (the base's mark of pages that hold their picture: named, as it asks) */
        return;
    }
    log_now(now->ms);
    for (int h = 0; h < 2; ++h) {           /* a sequence asked for while the clock is still (no ticks): in at once */
        static u32 last_ticks[2], still[2];
        if (ticks_seen[h] != last_ticks[h]) {
            last_ticks[h] = ticks_seen[h];
            still[h] = 0;
        } else if (still[h] < 100u)
            ++still[h];
        if (want[h] >= 0 && still[h] >= 6u) {
            const u32 was = op1f_mask();
            const int n = want[h];
            want[h] = -1;
            want_now[h] = 0;
            if (n >= 0 && n != cur[h])
                switch_to(h, n);
            op1f_unmask(was);
        }
    }
    /* saved 3 seconds after the take last changed, while nothing records */
    if (take_ver != seen_ver) {
        seen_ver = take_ver;
        dirty = 1;
        quiet_since = now->ms;
    }
    if (dirty && banks[0].state != OVERDUB && banks[1].state != OVERDUB && now->ms - quiet_since > 3000u) {
        dirty = 0;
        save();
    }
    if (now->page != &op1f_card_meat)
        frame_shift = 0;                    /* off its page: nothing held over to its knobs */
    if (now->page == &op1f_card_meat && now->canvas != 0) {
        op1f_page_stand_in(&op1f_card_meat, 0, 0);
        op1f_page_hold(&op1f_card_meat, 0); /* the picture kept: only what moves repainted */
        frame_shift = now->shift != 0;
        static u32 seen_turns, turned_at;
        if (erase_turns != seen_turns) {
            seen_turns = erase_turns;
            turned_at = now->ms;
        }
        static int frame_tells_shift;       /* the screen has said shift is down at least once: it can be believed */
        if (now->shift)
            frame_tells_shift = 1;
        if (!now->shift) {
            if (frame_tells_shift)
                key_shift = 0;              /* the screen says shift is up: never stuck down */
            if (cursor >= 0 && !aim && now->ms - turned_at > 1500u)
                cursor = -1;                /* the eraser put away a moment after shift (a flicker does not lose it) */
        }
        paint(now->canvas, now);
    } else {
        cursor = -1;
        aim = 0;
    }
}

/* fieldlook.h: the OP-1 Field's look for open-field packs, drawn from the frame function only.
 *
 *   - the Field palette (the four knobs, the greys, the light blue, near-black fills)
 *   - soft, anti-aliased shapes: strokes with round ends, rings, discs, pills, built up in a small tile of cover and
 *     laid on with op1f_paint_mask, so joins never double up
 *   - Inter, pre-rendered (fieldfont.h): a small face for words, a large light one for digits
 *
 * No division anywhere (a pack links no runtime): a shift-and-subtract divide and an integer square root of its own,
 * and everything else by multiplies and shifts. Coordinates of shapes are in sixteenths of a pixel (Q4). */
#ifndef FIELDLOOK_H
#define FIELDLOOK_H
#include "fieldfont.h"

/* ---------------------------------------------------------------- the palette (from the Field's own) */
#define FL_BLUE       OP1F_COLOUR(0x3c, 0x60, 0x87)
#define FL_OCHRE      OP1F_COLOUR(0x8a, 0x65, 0x3c)
#define FL_GREY       OP1F_COLOUR(0xa2, 0xa4, 0xa6)
#define FL_RED        OP1F_COLOUR(0xe5, 0x28, 0x17)
#define FL_LIGHT      OP1F_COLOUR(0xcd, 0xd0, 0xc2)
#define FL_DARK       OP1F_COLOUR(0x37, 0x3d, 0x42)
#define FL_LIGHT_BLUE OP1F_COLOUR(0x4c, 0x7d, 0xa8)
#define FL_INK        OP1F_COLOUR(0x00, 0x00, 0x05)
#define FL_DIM        OP1F_COLOUR(0x1c, 0x1f, 0x22)
static const unsigned FL_KNOB[4] = { FL_BLUE, FL_OCHRE, FL_GREY, FL_RED };
#define Q(v) ((v) << 4)

/* ---------------------------------------------------------------- arithmetic */
static __attribute__((unused)) unsigned fl_udiv(unsigned n, unsigned d)  /* n / d, by shift and subtract */
{
    if (d == 0u)
        return 0xffffffffu;
    unsigned q = 0, r = 0;
    for (int i = 31; i >= 0; --i) {
        r = (r << 1) | ((n >> i) & 1u);
        if (r >= d) {
            r -= d;
            q |= 1u << i;
        }
    }
    return q;
}

static __attribute__((unused)) unsigned fl_sqrt(unsigned v)              /* floor of the square root */
{
    unsigned r = 0, bit = 1u << 30;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else
            r >>= 1;
        bit >>= 2;
    }
    return r;
}

/* ---------------------------------------------------------------- shapes */
enum { FL_SEG = 1, FL_RING, FL_DISC };
struct fl_prim { int kind, x0, y0, x1, y1, r, hw, len, inv, kx, hs; int bx0, by0, bx1, by1; };
#define FL_PRIMS 96
#define FL_TILE 96
static struct fl_prim fl_list[FL_PRIMS];
static int fl_count;
static unsigned fl_colour;
static void *fl_cv;                              /* the canvas the frame is painting (fl_use) */

static __attribute__((unused)) void fl_use(void *canvas)
{
    fl_cv = canvas;
}
static unsigned char fl_tile[FL_TILE * FL_TILE];
#ifndef FL_EVALS_INC
#define FL_EVALS_INC
#endif

static __attribute__((unused)) void fl_begin(unsigned colour)
{
    fl_count = 0;
    fl_colour = colour;
}

static __attribute__((unused)) struct fl_prim *fl_add(int kind)
{
    if (fl_count >= FL_PRIMS)
        return 0;
    fl_list[fl_count].kind = kind;
    return &fl_list[fl_count++];
}

/* a stroke from (x0, y0) to (x1, y1), w sixteenths wide, round at its ends */
static __attribute__((unused)) void fl_seg(int x0, int y0, int x1, int y1, int w)
{
    struct fl_prim *p = fl_add(FL_SEG);
    if (!p)
        return;
    p->kind = FL_SEG;
    p->x0 = x0; p->y0 = y0; p->x1 = x1; p->y1 = y1;
    p->hw = w >> 1;
    const int dx = x1 - x0, dy = y1 - y0;
    p->len = (int)fl_sqrt((unsigned)(dx * dx + dy * dy));
    p->inv = p->len > 0 ? (int)fl_udiv(1u << 22, (unsigned)p->len) : 0;
    const int m = p->hw + 16;
    p->bx0 = (x0 < x1 ? x0 : x1) - m; p->bx1 = (x0 > x1 ? x0 : x1) + m;
    p->by0 = (y0 < y1 ? y0 : y1) - m; p->by1 = (y0 > y1 ? y0 : y1) + m;
    /* steep enough: each row's span found from where the line crosses it (kx: x per y, Q12; hs: the half span) */
    const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    p->kx = 0;
    p->hs = 0;
    if (ay >= 32 && ay * 4 >= ax) {
        const int k = (int)fl_udiv((unsigned)ax << 12, (unsigned)ay);
        p->kx = (dx < 0) != (dy < 0) ? -k : k;
        p->hs = (int)fl_udiv((unsigned)(m * (ax + ay)), (unsigned)ay) + 16;
    }
}

/* a ring round (cx, cy) of radius r, w sixteenths wide */
static __attribute__((unused)) void fl_ring(int cx, int cy, int r, int w)
{
    struct fl_prim *p = fl_add(FL_RING);
    if (!p)
        return;
    p->kind = FL_RING;
    p->x0 = cx; p->y0 = cy; p->r = r; p->hw = w >> 1;
    const int m = r + p->hw + 16;
    p->bx0 = cx - m; p->bx1 = cx + m; p->by0 = cy - m; p->by1 = cy + m;
}

/* a filled disc */
static __attribute__((unused)) void fl_disc(int cx, int cy, int r)
{
    if (r <= 0)
        return;
    struct fl_prim *p = fl_add(FL_DISC);
    if (!p)
        return;
    p->kind = FL_DISC;
    p->x0 = cx; p->y0 = cy; p->r = r; p->hw = 0;
    const int m = r + 16;
    p->bx0 = cx - m; p->bx1 = cx + m; p->by0 = cy - m; p->by1 = cy + m;
}

/* a pill: a box with its ends fully round, (x, y) its top-left, w by h, in pixels */
static __attribute__((unused)) void fl_pill(int x, int y, int w, int h)
{
    const int r = Q(h) >> 1;
    if (w > h + 2 && fl_cv) {               /* long: its body a plain box, only its round ends worked out */
        op1f_paint_box(fl_cv, x + (h >> 1), y, w - (h & ~1), h, fl_colour);
        fl_disc(Q(x) + r, Q(y) + r, r);
        fl_disc(Q(x + w) - r, Q(y) + r, r);
        return;
    }
    fl_seg(Q(x) + r, Q(y) + r, Q(x + w) - r, Q(y) + r, Q(h));
}

static __attribute__((unused)) int fl_cov_of(int edge)                   /* sixteenths inside the edge -> 0 .. 255 */
{
    return edge <= 0 ? 0 : edge >= 16 ? 255 : (edge * 255) >> 4;
}

static __attribute__((unused)) int fl_prim_cover(const struct fl_prim *p, int px, int py)
{
    if (p->kind == FL_SEG) {
        const int ax = px - p->x0, ay = py - p->y0, bx = p->x1 - p->x0, by = p->y1 - p->y0;
        const int along = ax * bx + ay * by, ll = p->len * p->len;
        int d;
        if (p->len == 0 || along <= 0)
            d = (int)fl_sqrt((unsigned)(ax * ax + ay * ay));
        else if (along >= ll) {
            const int qx = px - p->x1, qy = py - p->y1;
            d = (int)fl_sqrt((unsigned)(qx * qx + qy * qy));
        } else {
            int cr = ax * by - ay * bx;
            cr = cr < 0 ? -cr : cr;
            if (cr >= (p->hw + 16) * p->len)
                return 0;
            d = (int)(((unsigned)cr * (unsigned)p->inv) >> 22);
        }
        return fl_cov_of(p->hw + 8 - d);
    }
    const int dx = px - p->x0, dy = py - p->y0, d2 = dx * dx + dy * dy;
    const int ro = p->r + p->hw + 8, ri = p->r - p->hw - 8;          /* past these: none; inside: (for a disc) all */
    if (d2 >= ro * ro)
        return 0;
    if (p->kind == FL_DISC) {
        if (ri > 0 && d2 <= ri * ri)
            return 255;
    } else if (ri > 0 && d2 <= ri * ri)
        return 0;
    else {
        const int fo = p->r + p->hw - 8, fi = p->r - p->hw + 8;    /* wholly inside the ring's band */
        if (fo > fi && d2 <= fo * fo && d2 >= (fi > 0 ? fi * fi : 0))
            return 255;
    }
    const int d = (int)fl_sqrt((unsigned)d2);
    if (p->kind == FL_DISC)
        return fl_cov_of(p->r + 8 - d);
    const int off = d > p->r ? d - p->r : p->r - d;
    return fl_cov_of(p->hw + 8 - off);
}

/* everything added since fl_begin, laid on the canvas in its colour, a tile at a time */
static __attribute__((unused)) void fl_end(void *canvas)
{
    if (fl_count == 0)
        return;
    int x0 = 1 << 20, y0 = 1 << 20, x1 = -(1 << 20), y1 = -(1 << 20);
    for (int i = 0; i < fl_count; ++i) {
        const struct fl_prim *p = &fl_list[i];
        x0 = p->bx0 < x0 ? p->bx0 : x0; y0 = p->by0 < y0 ? p->by0 : y0;
        x1 = p->bx1 > x1 ? p->bx1 : x1; y1 = p->by1 > y1 ? p->by1 : y1;
    }
    x0 >>= 4; y0 >>= 4; x1 = (x1 >> 4) + 1; y1 = (y1 >> 4) + 1;
    x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0;
    x1 = x1 > 480 ? 480 : x1; y1 = y1 > 224 ? 224 : y1;
    for (int ty = y0; ty < y1; ty += FL_TILE)
        for (int tx = x0; tx < x1; tx += FL_TILE) {
            const int tw = x1 - tx < FL_TILE ? x1 - tx : FL_TILE, th = y1 - ty < FL_TILE ? y1 - ty : FL_TILE;
            int any = 0;
            for (int i = 0; i < tw * th; ++i)
                fl_tile[i] = 0;
            for (int k = 0; k < fl_count; ++k) {
                const struct fl_prim *p = &fl_list[k];
                int ax = (p->bx0 >> 4) - tx, ay = (p->by0 >> 4) - ty, bx = (p->bx1 >> 4) - tx + 1, by = (p->by1 >> 4) - ty + 1;
                ax = ax < 0 ? 0 : ax; ay = ay < 0 ? 0 : ay; bx = bx > tw ? tw : bx; by = by > th ? th : by;
                for (int y = ay; y < by; ++y) {
                    unsigned char *row = fl_tile + y * tw;
                    const int sy = Q(ty + y) + 8;
                    int xa = ax, xb = bx;          /* this row's span of the shape, where it can be worked out */
                    int ga = 1 << 20, gb = -(1 << 20);   /* a gap inside it (a ring's middle) */
                    if (p->kind == FL_SEG) {
                        if (p->kx) {
                            const int xc = p->x0 + (((sy - p->y0) * p->kx) >> 12);
                            const int a = ((xc - p->hs) >> 4) - tx, b = ((xc + p->hs) >> 4) - tx + 2;
                            xa = a > xa ? a : xa;
                            xb = b < xb ? b : xb;
                        }
                    } else {
                        const int dy = sy - p->y0, ro = p->r + p->hw + 16, ri = p->r - p->hw - 16;
                        if (dy * dy >= ro * ro)
                            continue;
                        const int xo = (int)fl_sqrt((unsigned)(ro * ro - dy * dy));
                        const int a = ((p->x0 - xo) >> 4) - tx, b = ((p->x0 + xo) >> 4) - tx + 2;
                        xa = a > xa ? a : xa;
                        xb = b < xb ? b : xb;
                        if (p->kind == FL_RING && ri > 0 && dy * dy < ri * ri) {
                            const int xi = (int)fl_sqrt((unsigned)(ri * ri - dy * dy));
                            ga = ((p->x0 - xi) >> 4) - tx + 1;
                            gb = ((p->x0 + xi) >> 4) - tx;
                        }
                    }
                    for (int x = xa; x < xb; ++x) {
                        if (x >= ga && x < gb) {
                            x = gb - 1;
                            continue;
                        }
                        const int c = fl_prim_cover(p, Q(tx + x) + 8, sy); FL_EVALS_INC;
                        if (c > row[x]) {
                            row[x] = (unsigned char)c;
                            any = 1;
                        }
                    }
                }
            }
            if (any)
                op1f_paint_mask(canvas, tx, ty, tw, th, fl_tile, tw, fl_colour);
        }
    fl_count = 0;
}

/* a rounded box's outline, x0..x1 by y0..y1 in pixels, its corners r pixels round, w sixteenths wide */
static __attribute__((unused)) void fl_rrect(int x0, int y0, int x1, int y1, int r, int w)
{
    static const short C4[5] = { 4096, 3784, 2896, 1567, 0 };   /* cos of 0, 22.5 .. 90 degrees, in 4096ths */
    const int cxs[4] = { x1 - r, x0 + r, x0 + r, x1 - r }, cys[4] = { y1 - r, y1 - r, y0 + r, y0 + r };
    const int sx[4] = { 1, -1, -1, 1 }, sy[4] = { 1, 1, -1, -1 };
    for (int k = 0; k < 4; ++k)
        for (int j = 0; j < 4; ++j) {
            const int ax = Q(cxs[k]) + sx[k] * ((Q(r) * C4[j]) >> 12), ay = Q(cys[k]) + sy[k] * ((Q(r) * C4[4 - j]) >> 12);
            const int bx = Q(cxs[k]) + sx[k] * ((Q(r) * C4[j + 1]) >> 12), by = Q(cys[k]) + sy[k] * ((Q(r) * C4[3 - j]) >> 12);
            fl_seg(ax, ay, bx, by, w);
        }
    fl_seg(Q(x0 + r), Q(y0), Q(x1 - r), Q(y0), w);
    fl_seg(Q(x0 + r), Q(y1), Q(x1 - r), Q(y1), w);
    fl_seg(Q(x0), Q(y0 + r), Q(x0), Q(y1 - r), w);
    fl_seg(Q(x1), Q(y0 + r), Q(x1), Q(y1 - r), w);
}

/* ---------------------------------------------------------------- words */
static __attribute__((unused)) int fl_text_width(const struct ff_glyph *g, const char *t)
{
    int w = 0;
    for (; *t; ++t) {
        const unsigned c = (unsigned char)*t;
        if (c >= 0x20u && c <= 0x7eu)
            w += g[c - 0x20u].adv;
    }
    return w;
}

/* t with its top (the face's ascent line) at y, from x */
static __attribute__((unused)) int fl_text(void *canvas, const struct ff_glyph *g, const unsigned char *pix, int x, int y, const char *t, unsigned col)
{
    for (; *t; ++t) {
        const unsigned c = (unsigned char)*t;
        if (c < 0x20u || c > 0x7eu)
            continue;
        const struct ff_glyph *q = &g[c - 0x20u];
        if (q->w)
            op1f_paint_mask(canvas, x + q->dx, y + q->dy, q->w, q->h, pix + q->off, q->w, col);
        x += q->adv;
    }
    return x;
}

#define FL_SMALL(c, x, y, t, col) fl_text((c), FF_S, FF_S_PIX, (x), (y), (t), (col))
#define FL_LARGE(c, x, y, t, col) fl_text((c), FF_L, FF_L_PIX, (x), (y), (t), (col))
#define FL_MEDIUM(c, x, y, t, col) fl_text((c), FF_M, FF_M_PIX, (x), (y), (t), (col))

static __attribute__((unused)) void fl_small_centred(void *c, int mid, int y, const char *t, unsigned col)
{
    FL_SMALL(c, mid - (fl_text_width(FF_S, t) >> 1), y, t, col);
}

static __attribute__((unused)) void fl_medium_centred(void *c, int mid, int y, const char *t, unsigned col)
{
    FL_MEDIUM(c, mid - (fl_text_width(FF_M, t) >> 1), y, t, col);
}

static __attribute__((unused)) void fl_large_centred(void *c, int mid, int y, const char *t, unsigned col)
{
    FL_LARGE(c, mid - (fl_text_width(FF_L, t) >> 1), y, t, col);
}

/* The four knobs along the bottom, as the Field shows its own: each name in its knob's colour, and under it a thin
 * track with a round-ended fill to the value (0 .. 256). */
static __attribute__((unused)) void fl_knob_row(void *c, const char *const names[4], const int amount256[4], const int show_bar[4])
{
    for (int i = 0; i < 4; ++i) {
        const int mid = 60 + i * 120;
        fl_small_centred(c, mid, 180, names[i], FL_KNOB[i]);
        if (!show_bar[i])
            continue;
        fl_begin(FL_DARK);
        fl_seg(Q(mid - 36), Q(206), Q(mid + 36), Q(206), Q(2));
        fl_end(c);
        const int a = amount256[i] < 0 ? 0 : amount256[i] > 256 ? 256 : amount256[i];
        fl_begin(FL_KNOB[i]);
        fl_seg(Q(mid - 36), Q(206), Q(mid - 36) + ((Q(72) * a) >> 8), Q(206), Q(4));
        fl_end(c);
    }
}

#endif

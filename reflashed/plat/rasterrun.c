/* The rasteriser's antialiased scanlines: the active edges walk each sub-scanline (PaintActive), every change
 * of the visible fills ends a slab, whose stack of fills goes into the runs of the pixel row (PaintSlab), and
 * PaintAARuns turns the runs into pixels. Same results as AIR's (air_orig_*), without its cost here: a split
 * run copied all 384 bytes of its stacks (wasm's memory.copy is a call out), every sub-scanline's stack was
 * composited even when equal to the one below, and rows of plain translucent fills went through three calls
 * each. tests/movies/src/rasterfuzz compares the two. tools/air/irpatch.txt renames AIR's. */
#include <wasm_simd128.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
#define I32(p, o) (*(int32_t *)((char *)(p) + (o)))
#define U8(p, o) (*(u8 *)((char *)(p) + (o)))
typedef char C; /* CRaster */
typedef struct Col Col;

struct Col { /* RColor */
  void *vt;
  u32 at, order;
  u64 c __attribute__((packed, aligned(4)));
  C *r;
  Col *next, *prev, *hint;
  int s36;
  Col *clip;
  u8 clear, visible, type, b47;
  int s48;
  void (*draw)(Col *, int, int, int);
  void (*comp)(Col *, int, int, u64 *);
  void (*calc)(Col *, int);
  int s64;
  void *blend;
};

typedef struct {
  int n, fixed;
  u64 v;

  struct {
    int mode;
    u64 s;
  } op[24];
} Steps; /* over v if fixed, else what is on the surface */

typedef struct Run {
  struct Run *next;
  int x0, x1, depth;
  u8 varies, differ, clear, blend, n[16];
  Col *st[][24];
} Run;

typedef struct {
  int i, count;
  char *block;
  int s12, s16, s20, size;
} Alloc; /* RRunAllocator */

typedef struct Edge {
  struct Edge *next, *prev;
  int x, y1;

  union {
    int i;
    float f;
  } u[6];

  int steps;
  Col *c1, *c2;
  int8_t wind, type;
  u8 rule, kind;
} Edge;

_Static_assert(__builtin_offsetof(Col, r) == 20 && __builtin_offsetof(Col, clip) == 40 &&
                   __builtin_offsetof(Col, draw) == 52 && __builtin_offsetof(Col, blend) == 68,
               "RColor");
_Static_assert(__builtin_offsetof(Run, n) == 20 && __builtin_offsetof(Run, st) == 36, "RRun");
_Static_assert(__builtin_offsetof(Edge, steps) == 40 && __builtin_offsetof(Edge, wind) == 52, "RActiveEdge");
#define HEAD(c) (*(Col **)(c))
#define TAIL(c) (*(Col **)((c) + 4))
#define EDGES(c) (*(Edge **)((c) + 12))
#define RUNS(c) (*(Run **)((c) + 48))
#define CUR(c) (*(Run **)((c) + 52))
#define AA(c) I32(c, 72)
#define OVER(c) U8(c, 88) /* over what is on the surface: 0 once the background is a fill of its own */
#define LASTX(c) I32(c, 212)
#define DRAW(c) (*(void (**)(C *, int, int, const u64 *, int))((c) + 252))
#define BACK(c) (*(void (**)(C *, int, int, u64 *))((c) + 256))
#define MASK 0x00ff00ff00ff00ffull
#define ALPHA(v) ((u32)((v) >> 48))

char *_ZN13RRunAllocator10AllocBlockEv(Alloc *);
void _ZN7CRaster9SetYCoordEi(C *, int);
void _ZN7CRaster12DrawRGBASlabEiiPK4RGBI(C *, int, int, const u64 *);
void _ZN7CRaster13DrawRGBAPixelEiPK4RGBI(C *, int, const u64 *);
void _ZN7CRaster13DrawRGBSlab32EPS_iiPK4RGBIb(C *, int, int, const u64 *, int);
void _ZN7CRaster15GetBackground32EPS_iiP4RGBI(C *, int, int, u64 *);
void _ZNK4RRun9CalcColorEiiP4RGBI(Run *, int, int, u64 *);
void *_ZN10BlendStack11GetColorMapEP7CRasterPi(u8 *, C *, int *);
void _Z13ApplyColorMapPK9RColorMapP4RGBIi(void *, u64 *, int);
void _ZN7CRaster18CompositeSolidSlabEPK6RColoriiP4RGBI(Col *, int, int, u64 *);
void air_blend_rgb(const u64 *s, u64 *d, int n, int mode, int solid, void *shader);
void air_orig_BlendPixel(const u64 *s, u64 *d, int mode, void *shader);
void air_orig_PaintSlab(C *, int);
void air_orig_PaintAARuns(C *);
void air_orig_CompositeSlab(C *, int, int, Col **, int);

/* s over d, each of the four channels: s + (d * (256 - alpha) >> 8), as AIR's two 32-bit halves */
static inline u64 over(u64 d, u64 s) {
  return (s + (d * (256 - ALPHA(s)) >> 8 & 0x00ffffff00ffffffull)) & MASK;
}

/* the same where a channel may have more than 8 bits */
static inline u64 halves(u64 v, u32 k) {
  return (u64)((u32)(v >> 32) * k) << 32 | (u32)((u32)v * k);
}

static inline Run *newrun(C *c) {
  Alloc *a = *(Alloc **)(c + 92);
  return a->i < a->count ? (Run *)(a->block + a->size * a->i++) : (Run *)_ZN13RRunAllocator10AllocBlockEv(a);
}

/* a new run from x on after r, which ends there */
static inline Run *split(C *c, Run *r, int x) {
  Run *n = newrun(c);
  if (!n) {
    return 0;
  }
  n->next = r->next;
  n->x1 = r->x1;
  n->depth = r->depth;
  I32(n, 16) = I32(r, 16);
  I32(n, 20) = I32(r, 20); /* no vectors: x1 and depth have just been written */
  for (int l = 0; l < r->depth; l++) {
    n->st[l][0] = r->st[l][0];
    if (r->clear) {
      for (int i = 1; i < r->n[l]; i++) {
        n->st[l][i] = r->st[l][i];
      }
    }
  }
  n->x0 = x;
  r->x1 = x;
  r->next = n;
  return n;
}

/* the fills now visible, topmost first down to the first opaque one, as one more sub-scanline of r */
static inline void level(C *c, Run *r) {
  Col *f = HEAD(c);
  int max = I32(f->r, 220), l = r->depth, i = 0;
  Col **st = r->st[l], **st0 = r->st[0];
  for (;;) {
    if (f->clip) {
      if (f->type == 5) {
        goto next;
      }
      for (Col *k = f->clip;;) {
        if (!k->visible) {
          goto next;
        }
        k = k->clip;
        if (k == (Col *)1) {
          break;
        }
      }
    }
    st[i] = f;
    if (st0[i] != f) {
      r->differ = 1;
    }
    if (f->type) {
      r->varies = 1;
    }
    i++;
    if (!f->clear) {
      break;
    }
    if (f->type == 3 || f->blend) {
      r->blend = r->varies = 1;
    }
    r->clear = 1;
  next:
    f = f->next;
    if (!f) {
      break;
    }
    i -= i >= max;
  }
  if (!i) {
    return;
  }
  r->depth = l + 1;
  r->n[l] = i;
  if ((u32)i != r->n[0]) {
    r->differ = 1;
  }
}

/* A run ending where a slab starts leaves an empty one behind. Over the surface's own pixels it draws
 * nothing, but it asks its fills for their colour there, and gradients and bitmaps keep the answer for the
 * pixel's other runs (one off in their alpha, at times): only a pixel row with nothing but plain colours, on
 * its edges and those starting in it, can do without. */
static int skipempty;

static inline int plainrow(C *c) {
  if (!OVER(c)) {
    return 0;
  }
  for (Edge *e = EDGES(c); e; e = e->next) {
    if ((e->c1 && e->c1->type) || (e->c2 && e->c2->type)) {
      return 0;
    }
  }
  char **rows = *(char ***)(c + 16);
  int y = I32(c, 28) - I32(c, 120), end = y + AA(c);
  if (end > I32(c, 24)) {
    end = I32(c, 24);
  }
  while (++y < end) {
    for (char *e = rows[y]; e; e = *(char **)(e + 4)) {
      for (int k = 8; k <= 12; k += 4) {
        Col *f = *(Col **)(e + k);
        if (f && f->type) {
          return 0;
        }
      }
    }
  }
  return 1;
}

static inline void slab(C *c, int x) {
  if (AA(c) == 1) {
    air_orig_PaintSlab(c, x);
    return;
  }
  int x0 = LASTX(c);
  LASTX(c) = x;
  if (!HEAD(c)) {
    return;
  }
  Run *r = CUR(c);
  if (!r || r->x0 >= x) {
    return;
  }
  int skip = x0 + skipempty;
  while (r->x1 < skip) {
    if (!(r = r->next)) {
      CUR(c) = 0;
      return;
    }
  }
  if (r->x0 < x0 && !(r = split(c, r, x0))) {
    CUR(c) = 0;
    return;
  }
  for (; r && r->x0 < x; r = r->next) {
    if (r->x1 > x) {
      Run *n = split(c, r, x);
      level(c, r);
      r = n;
      break;
    }
    level(c, r);
  }
  CUR(c) = r;
}

void _ZN7CRaster9PaintSlabEi(C *c, int x) {
  slab(c, x);
}

static inline int solid(Col *f) {
  return !f->clear && !f->clip && !f->blend;
} /* hides whatever is below */

static inline void show(C *c, Col *f, int x) {
  Col *t = TAIL(c), *e = HEAD(c), **link;
  int hidden = 0;
  if (t && f->order <= t->order) {
    for (; e; e = e->next) {
      if (solid(e)) {
        hidden = 1;
        break;
      }
    }
    link = &t->next;
  } else {
    for (link = &HEAD(c); e && f->order < e->order; link = &e->next, e = *link) {
      if (solid(e)) {
        hidden = 1;
        break;
      }
    }
    Col *h = f->hint;
    if (h && (h->next || h->prev)) {
      link = &h->next;
      e = *link;
    }
    while (e && f->order < e->order) {
      link = &e->next;
      e = *link;
    }
  }
  if (!hidden) {
    slab(c, x);
  }
  e = *link;
  if (!e) {
    f->next = 0;
    f->prev = t = TAIL(c);
    if (t) {
      t->next = f;
    }
    TAIL(c) = f;
  } else if (e != f) {
    f->next = e;
    f->prev = e->prev;
    e->prev = f;
  }
  *link = f;
  f->hint = f->prev;
}

static inline void hide(C *c, Col *f, int x) {
  Col *e = HEAD(c);
  for (;; e = e->next) {
    if (!e || e == f) {
      slab(c, x);
      break;
    }
    if (solid(e)) {
      break;
    }
  }
  *(f->prev ? &f->prev->next : &HEAD(c)) = f->next;
  *(f->next ? &f->next->prev : &TAIL(c)) = f->prev;
  f->next = f->prev = 0;
}

static inline void toggle(C *c, Col *f, int x) {
  if (f->visible) {
    hide(c, f, x);
    f->visible = 0;
  } else {
    show(c, f, x);
    f->visible = 1;
  }
}

static inline void clearfills(C *c) {
  for (Col *f = HEAD(c), *n; f; f = n) {
    n = f->next;
    f->visible = 0;
    f->prev = f->next = 0;
  }
  HEAD(c) = TAIL(c) = 0;
}

static inline int fix16(int v) {
  return (int)((u32)v + 32768) >> 16;
}

static inline int toint(float f) {
  return (int)__builtin_rintf(f);
}

/* e's x at sub-scanline y; the kinds: a line and two sorts of curves, 16.16 and float */
static inline void step(C *c, Edge *e, int y) {
  int yf = (int)((u32)y << 16), x = e->x;
  float yy = (float)y;
  int moved = 1;
#define I(k) e->u[k].i
#define F(k) e->u[k].f
  switch (e->kind) {
  case 1:
    I(0) += I(2);
    e->x = fix16(I(0));
    moved = x != e->x || U8(c, 8);
    break;
  case 2: {
    int px = I(0), py = I(1), dx = I(2), dy = I(3), n = e->steps;
    while (n > -1 && py < yf) {
      py += dy >> 8;
      dy += I(5);
      px += dx >> 8;
      dx += I(4);
      n--;
    }
    I(0) = px;
    I(1) = py;
    I(2) = dx;
    I(3) = dy;
    e->steps = n;
    e->x = fix16(px);
    break;
  }
  case 3: {
    int ox = I(0), oy = I(1), px = ox, py = oy;
    while (yf > py && e->steps > -1) {
      py += I(3) >> 8;
      I(3) += I(5);
      px += I(2) >> 8;
      I(2) += I(4);
      e->steps--;
    }
    I(0) = px;
    I(1) = py;
    int d = py - oy;
    u32 add = 0;
    if (d) {
      int64_t p = (int64_t)(yf - py) * (px - ox);
      int m = (int)((p >> 16) + (p >> 15 & 1));
      if (m) {
        int64_t q = ((int64_t)m << 17) / d, h = q >> 1;
        int bit = q & 1;
        if (q > 4294967295ll) {
          add = 2147483647u + bit;
        } else {
          int v = h > -2147483648ll ? (int)h : (int)0x80000000;
          add = (u32)v + (u32)(v < 0 ? -bit : bit);
        }
      }
    }
    e->x = fix16((int)((u32)px + add));
    break;
  }
  case 4:
    e->x = toint(F(0) + F(2) * (yy - F(1)));
    moved = x != e->x || U8(c, 8);
    break;
  case 5: {
    float px = F(0), py = F(1), dx = F(2), dy = F(3);
    int n = e->steps;
    while (n > -1 && py < yy) {
      py = dy + py;
      dy = F(5) + dy;
      px = dx + px;
      dx = F(4) + dx;
      n--;
    }
    F(0) = px;
    F(1) = py;
    F(2) = dx;
    F(3) = dy;
    e->steps = n;
    e->x = toint(px);
    break;
  }
  case 6: {
    float ox = F(0), oy = F(1), px = ox, py = oy;
    while (py < yy && e->steps > -1) {
      py += F(3);
      F(3) += F(5);
      px += F(2);
      F(2) += F(4);
      e->steps--;
    }
    F(0) = px;
    F(1) = py;
    float d = py - oy;
    e->x = toint(d != 0 ? px + (px - ox) * (yy - py) / d : px);
    break;
  }
  default: return;
  }
  U8(c, 8) = moved;
}

void _ZN7CRaster11PaintActiveEv(C *c) {
  int y = I32(c, 28) + 1;
  if (AA(c) != 1) {
    if (!RUNS(c)) {
      Run *r = RUNS(c) = newrun(c);
      if (!r) {
        return;
      }
      __builtin_memset(r, 0, 36);
      r->x0 = I32(c, 112);
      r->x1 = I32(c, 116);
      skipempty = plainrow(c);
    }
    CUR(c) = RUNS(c);
  } else {
    _ZN7CRaster9SetYCoordEi(c, y - 1);
  }
  clearfills(c);
  for (Edge *e = EDGES(c), *next; e; e = next) {
    int x = e->x;
    Col *f = e->c1;
    if (e->rule == 0) {
      toggle(c, f, x);
      toggle(c, e->c2, x);
    } else if (e->rule == 1) {
      toggle(c, f, x);
    } else if (!f->visible) {
      show(c, f, x);
      f->visible += e->wind;
    } else {
      u8 v = f->visible + e->wind;
      if (!v) {
        hide(c, f, x);
      }
      f->visible = v;
    }
    next = e->next;
    if (e->y1 > y) {
      step(c, e, y);
      continue;
    }
    I32(c, 372 + 4 * e->type)--;
    if (e->prev) {
      e->prev->next = next;
    } else if (EDGES(c) == e) {
      EDGES(c) = next;
    }
    if (next) {
      next->prev = e->prev;
    }
    e->prev = e->next = 0;
  }
  clearfills(c);
}

/* Blend modes. AIR goes through the nested layers (BlendStack) for each pixel; of plain fills everything but
 * the surface's pixel is the same all along the row, so that a stack comes to a few steps: a mode and the
 * colour to blend. Spans and the pixels at edges get their own, as AIR's CompositeBlendSlab leaves out colour
 * transforms where CalcBlendColor doesn't. */
#define COUNT(b) (b)[0]
#define LEVEL(b) (b)[1]
#define ID(b, i) (((uint16_t *)((b) + 2))[i])
#define MODE(b, i) (b)[50 + (i)]

static inline void step1(Steps *t, int mode, u64 s, int row) {
  if (!t->fixed) {
    t->op[t->n].mode = mode;
    t->op[t->n++].s = s;
  } else if (row) {
    air_blend_rgb(&s, &t->v, 1, mode, 1, 0);
  } else {
    air_orig_BlendPixel(&s, &t->v, mode, 0);
  }
}

/* the fills st[n - 1] and up of one layer; returns how many are left, -1 if it can't be done here */
static int layer(Steps *t, Col **st, int n, int level, int row) {
  int at = level > 0 ? level : 0, id = ID((u8 *)st[n - 1]->blend, at);
  while (n > 0) {
    Col *f = st[n - 1];
    u8 *b = f->blend;
    if (!b || at >= COUNT(b) || ID(b, at) != id) {
      return n;
    }
    int k = level + 1, mode;
    while ((mode = MODE(b, k)) == 1 && ++k < COUNT(b))
      ;
    if (mode == 15) {
      return -1;
    }
    if (level < 0 && !U8(f->r, 225)) { /* alpha and erase need a surface with alpha */
      int i = k;
      while (i < COUNT(b) && (u32)(MODE(b, i) - 11) > 1) {
        i++;
      }
      if (i < COUNT(b)) {
        n--;
        continue;
      }
    }
    u8 *o = n > 1 ? st[n - 2]->blend : 0;
    if (o && COUNT(b) > k && COUNT(o) > k && ID(b, k) == ID(o, k)) {
      Steps in;
      in.n = 0;
      in.fixed = 1;
      in.v = 0;
      if ((n = layer(&in, st, n, k, row)) < 0) {
        return -1;
      }
      LEVEL(b) = k;
      void *m = _ZN10BlendStack11GetColorMapEP7CRasterPi(b, f->r, 0);
      if (m) {
        _Z13ApplyColorMapPK9RColorMapP4RGBIi(m, &in.v, 1);
      }
      step1(t, mode, in.v, row);
      continue;
    }
    u64 v = f->c;
    LEVEL(b) = k | 128;
    if (!row || mode > 1) {
      int i = 0;
      void *m;
      while ((m = _ZN10BlendStack11GetColorMapEP7CRasterPi(b, f->r, &i))) {
        _Z13ApplyColorMapPK9RColorMapP4RGBIi(m, &v, 1);
      }
    }
    step1(t, mode, v, row);
    n--;
  }
  return n;
}

/* the row's stacks so far; steps[0] for pixels, steps[1] for spans */
#define PLANS 128

static struct Plan {
  int n, can, row;
  Col *f[24];
  Steps steps[2];
} plans[PLANS];

static int planrow;

static int prepare(Steps *t, C *c, Col **st, int n) {
  for (int i = 0; i < n; i++) {
    Col *f = st[i];
    if (f->type || f->r != c ||
        (void *)f->comp != (void *)_ZN7CRaster18CompositeSolidSlabEPK6RColoriiP4RGBI ||
        (!f->blend && f->clear > 1)) {
      return 0;
    }
  }
  Col *last = st[n - 1];
  int opaque = !last->clear && !last->blend;
  if (opaque && ALPHA(last->c) != 255) {
    return 0;
  }
  for (int row = 0; row < 2; row++, t++) {
    int i = n;
    t->n = 0;
    t->fixed = opaque;
    if (opaque) {
      t->v = last->c;
      i--;
    }
    while (i > 0) {
      if (st[i - 1]->blend) {
        if ((i = layer(t, st, i, -1, row)) < 0) {
          return 0;
        }
      } else {
        step1(t, 1, st[--i]->c, row);
      }
    }
  }
  return 1;
}

/* 0: not here */
static __attribute__((noinline)) Steps *plan(C *c, Col **st, int n) {
  if (n < 1 || n > 24) {
    return 0;
  }
  u32 h = n;
  for (int i = 0; i < n; i++) {
    h = (h ^ (u32)st[i]) * 0x9e3779b1u;
  }
  struct Plan *p = plans + (h >> 25);
  int i = p->n == n && p->row == planrow ? 0 : n + 1;
  while (i < n && p->f[i] == st[i]) {
    i++;
  }
  if (i != n) {
    p->n = n;
    p->row = planrow;
    for (i = 0; i < n; i++) {
      p->f[i] = st[i];
    }
    p->can = prepare(p->steps, c, st, n);
  }
  return p->can ? p->steps : 0;
}

static inline u32 *direct(C *c, int x0, int x1);
static inline u64 backset(C *c);

static inline u64 under(C *c, int x) {
  u32 *d = direct(c, x, x + 1);
  u64 v = 0;
  if (d) {
    return wasm_i64x2_extract_lane(wasm_u16x8_extend_low_u8x16(wasm_v128_load32_zero(d)), 0) | backset(c);
  }
  BACK(c)(c, x, x + 1, &v);
  return v;
}

static inline u64 pixel(Steps *t, u64 v) {
  if (t->fixed) {
    return t->v;
  }
  for (int i = 0; i < t->n; i++) {
    u64 q = t->op[i].s;
    int mode = t->op[i].mode;
    if (mode > 2) {
      air_orig_BlendPixel(&q, &v, mode, 0);
      continue;
    }
    u32 k = 256 - ALPHA(q), lo = ((u32)v * k >> 8) + (u32)q, hi = ((u32)(v >> 32) * k >> 8) + (u32)(q >> 32);
    v = ((u64)hi << 32 | lo) & MASK;
  }
  return v;
}

static __attribute__((noinline)) void blendspan(C *c, int x0, int x1, Steps *t) {
  u64 b[256] __attribute__((aligned(16)));
  if (t->fixed) {
    v128_t v = wasm_i64x2_splat(t->v);
    int n = x1 - x0 < 256 ? x1 - x0 : 256;
    for (int i = 0; i < n; i += 2) {
      wasm_v128_store(b + i, v);
    }
  }
  for (int e; x0 < x1; x0 = e) {
    e = x1 - x0 > 256 ? x0 + 256 : x1;
    if (!t->fixed) {
      BACK(c)(c, x0, e, b);
      for (int i = 0; i < t->n; i++) {
        air_blend_rgb(&t->op[i].s, b, e - x0, t->op[i].mode, 1, 0);
      }
    }
    DRAW(c)(c, x0, e, b, 0);
  }
}

static __attribute__((noinline)) u64 blended(Run *r, int x, int y) {
  C *c = r->st[0][0]->r;
  u64 d = under(c, x), v;
  u32 lo = 0, hi = 0;
  Steps *t;
  int l = r->depth;
  if (!r->differ) {
    if ((t = plan(c, r->st[0], r->n[0]))) {
      return halves(pixel(t, d), l);
    }
  } else {
    while (l && (t = plan(c, r->st[l - 1], r->n[l - 1]))) {
      v = pixel(t, d);
      lo += (u32)v;
      hi += (u32)(v >> 32);
      l--;
    }
    if (!l) {
      return (u64)hi << 32 | lo;
    }
  }
  _ZNK4RRun9CalcColorEiiP4RGBI(r, x, y, &v);
  return v;
}

/* the colour of r at pixel x: the sum of its sub-scanlines' */
static inline u64 fill(Col *f, int x, u32 at, int opaque) {
  if (f->at != at) {
    if (f->type) {
      f->calc(f, x);
      if (opaque && f->type != 8) {
        ((uint16_t *)&f->c)[3] = 255;
      }
    }
    f->at = at;
  }
  return f->c;
}

static inline u64 color(Run *r, int x, int y) {
  if (r->blend) {
    return blended(r, x, y);
  }
  u32 at = (u32)y << 16 | (x & 65535);
  int l = r->depth;
  if (!r->clear) {
    if (!r->differ) {
      return fill(r->st[l - 1][0], x, at, 1) * l;
    }
    u64 s = 0;
    while (l--) {
      s += fill(r->st[l][0], x, at, 1);
    }
    return s;
  }
  u64 s = 0, v = 0;
  Col **last = 0;
  int ln = 0;
  while (l--) {
    int n = r->n[l];
    Col **st = r->st[l];
    if (last && n == ln) {
      int i = 0;
      while (i < n && st[i] == last[i]) {
        i++;
      }
      if (i == n) {
        s += v;
        continue;
      }
    }
    last = st;
    ln = n;
    v = 0;
    if (n) {
      v = fill(st[n - 1], x, at, 0);
      for (int i = n - 2; i >= 0; i--) {
        v = over(v, fill(st[i], x, at, 0));
      }
    }
    if (!r->differ) {
      return v * r->depth;
    }
    s += v;
  }
  return s;
}

/* 32-bit surface with AIR's plain row copies: the pixel's address, or 0 (another format, out of the surface)
 */
static inline u32 *direct(C *c, int x0, int x1) {
  u32 *d = (u32 *)I32(c, 60);
  if ((u32)(I32(c, 240) - 1) > 1 || !d || BACK(c) != _ZN7CRaster15GetBackground32EPS_iiP4RGBI ||
      (void *)DRAW(c) != (void *)_ZN7CRaster13DrawRGBSlab32EPS_iiPK4RGBIb) {
    return 0;
  }
  d += I32(c, 248);
  return d + x1 <= (u32 *)((char *)I32(c, 228) + I32(c, 236) * I32(c, 244)) ? d + x0 : 0;
}

static inline u64 backset(C *c) {
  return U8(c, 225) && I32(c, 240) != 2 ? 0x00ff000000000000ull : 0;
}

typedef struct {
  C *c;
  u64 v;
  int x, shift, x0, x1;
} Pix;

static inline void flush(Pix *p) {
  C *c = p->c;
  u64 v = p->v;
  p->v = 0;
  if (!ALPHA(v)) {
    if (OVER(c) || p->x >= p->x1 || p->x < p->x0) {
      return;
    }
  } else {
    v = v >> p->shift & MASK;
  }
  u32 *d;
  if (ALPHA(v) != 255 && OVER(c) && (d = direct(c, p->x, p->x + 1))) {
    v128_t b = wasm_u16x8_extend_low_u8x16(wasm_v128_load32_zero(d));
    v = over(wasm_i64x2_extract_lane(b, 0) | backset(c), v);
    b = wasm_i64x2_splat(v);
    wasm_v128_store32_lane(d, wasm_u8x16_narrow_i16x8(b, b), 0);
    return;
  }
  _ZN7CRaster13DrawRGBAPixelEiPK4RGBI(c, p->x, &v);
}

static inline void add(Pix *p, int x, u64 v, int w, int wide) {
  if (p->x != x) {
    flush(p);
    p->x = x;
  }
  if (!wide) {
    p->v += v * w;
  } else {
    u64 a = halves(v, w);
    p->v = (u64)((u32)(p->v >> 32) + (u32)(a >> 32)) << 32 | (u32)((u32)p->v + (u32)a);
  }
}

void _ZN7CRaster13CompositeSlabEiiPP6RColori(C *c, int x0, int x1, Col **st, int n) {
  u32 *d;
  int i = 0;
  while (i < n && !st[i]->type && !st[i]->blend && st[i]->clear < 2) {
    i++;
  }
  if (n < 1 || i < n || x1 <= x0 || !(d = direct(c, x0, x1))) {
    air_orig_CompositeSlab(c, x0, x1, st, n);
    return;
  }
  /* plain fills only: over an opaque one it is one colour */
  if (!st[n - 1]->clear) {
    u64 t = st[n - 1]->c;
    for (i = n - 2; i >= 0; i--) {
      t = over(t, st[i]->c);
    }
    v128_t f = wasm_i64x2_splat(t & MASK);
    f = wasm_u8x16_narrow_i16x8(f, f);
    int w = x1 - x0;
    for (; w >= 4; w -= 4, d += 4) {
      wasm_v128_store(d, f);
    }
    for (; w > 0; w--, d++) {
      wasm_v128_store32_lane(d, f, 0);
    }
    return;
  }
  v128_t set = wasm_i64x2_splat(backset(c)), low = wasm_i16x8_const_splat(255), s[24], k[24];
  for (i = 0; i < n; i++) {
    s[i] = wasm_i64x2_splat(st[i]->c);
    k[i] = wasm_i16x8_splat(256 - (int)(uint16_t)ALPHA(st[i]->c));
  }
#define COMP(v)                \
  for (i = n - 1; i >= 0; i--) \
  v = wasm_v128_and(wasm_i16x8_add(s[i], wasm_u16x8_shr(wasm_i16x8_mul(v, k[i]), 8)), low)
  int w = x1 - x0;
  for (; w >= 4; w -= 4, d += 4) {
    v128_t v = wasm_v128_load(d), a = wasm_v128_or(set, wasm_u16x8_extend_low_u8x16(v)),
           b = wasm_v128_or(set, wasm_u16x8_extend_high_u8x16(v));
    COMP(a);
    COMP(b);
    wasm_v128_store(d, wasm_u8x16_narrow_i16x8(a, b));
  }
  for (; w > 0; w--, d++) {
    v128_t a = wasm_v128_or(set, wasm_u16x8_extend_low_u8x16(wasm_v128_load32_zero(d)));
    COMP(a);
    wasm_v128_store32_lane(d, wasm_u8x16_narrow_i16x8(a, a), 0);
  }
}

/* a row's span of run r whose sub-scanlines are not all the same, or not all there */
static __attribute__((noinline)) int span(C *c, Run *r, int x0, int x1, int y, int sh, u64 *v, int have) {
  u64 buf[258], *b = (u64 *)(((uintptr_t)buf + 15) & ~15);
  for (int e; x0 < x1; x0 = e) {
    e = x1 < x0 + 256 ? x1 : x0 + 256;
    if (r->varies) {
      for (int x = x0; x < e; x++) {
        b[x - x0] = color(r, x, y) >> sh & MASK;
      }
    } else {
      if (!have) {
        *v = color(r, x0, y);
        have = 1;
      }
      u64 t = *v >> sh & MASK;
      for (int i = 0; i < e - x0; i++) {
        b[i] = t;
      }
    }
    if (r->depth == AA(c) && !r->clear) {
      DRAW(c)(c, x0, e, b, OVER(c) != 0);
    } else {
      _ZN7CRaster12DrawRGBASlabEiiPK4RGBI(c, x0, e, b);
    }
  }
  return have;
}

void _ZN7CRaster11PaintAARunsEv(C *c) {
  int aa = AA(c);
  if (aa != 4 && aa != 2) {
    air_orig_PaintAARuns(c);
    return;
  }
  int sh = aa >> 1, m = aa - 1, y = I32(c, 28) >> sh;
  _ZN7CRaster9SetYCoordEi(c, y);
  Pix p = {c, 0, -32000, aa, I32(c, 112) >> sh, I32(c, 116) >> sh};
  Run *r = RUNS(c);
  RUNS(c) = 0;
  planrow++;
  for (; r; r = r->next) {
    if (!r->depth) {
      continue;
    }
    int x0 = r->x0 >> sh, x1 = r->x1 >> sh, a = r->x0 & m, b = r->x1 & m, have = 0;
    u64 v = 0;
    if (x0 == x1) {
      add(&p, x1, color(r, x1, y), b - a, r->blend);
      continue;
    }
    if (a) {
      v = color(r, x0, y);
      have = 1;
      add(&p, x0, v, aa - a, r->blend);
      x0++;
    }
    if (x0 < x1) {
      if (!r->differ && r->depth == aa) {
        Col **st = r->st[0];
        Steps *t;
        if (r->blend && (t = plan(c, st, r->n[0]))) {
          blendspan(c, x0, x1, t + 1);
        } else if (r->clear) {
          _ZN7CRaster13CompositeSlabEiiPP6RColori(c, x0, x1, st, r->n[0]);
        } else {
          st[0]->draw(st[0], x0, x1, 1);
        }
      } else {
        have = span(c, r, x0, x1, y, sh, &v, have);
      }
    }
    if (b) {
      if (r->varies || !have) {
        v = color(r, x1, y);
      }
      add(&p, x1, v, b, r->blend);
    }
  }
  flush(&p);
}

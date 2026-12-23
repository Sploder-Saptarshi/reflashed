// Geometry as Flash Player has it.
// CorePlayer's API version (field 295) is the movie's in AIR, and always the newest in Flash Player, which
// gives localToGlobal, getBounds and the hit tests one behaviour for every SWF version. irpatch.txt makes
// splayer, sobject, telesocket and urlstream read this one instead. 76: AIR 32's kApiVersion_VM_INTERNAL, as
// CorePlayer's constructor sets it.
int air_newest_api = 76;
// GetBoundingBox and LocalToGlobalBoundingBox ask the version of the object's own movie: up to SWF 10 the
// bounds come from the objects' matrices as they are now, later ones from what was last laid out.
int _ZN7SObject18CalcSObjectVersionEv(int obj);

int air_bounds_api(int obj) {
  return _ZN7SObject18CalcSObjectVersionEv(obj) > 10 ? air_newest_api : 1;
}

// LocalToGlobalBoundingBox (hitTestObject, hitTestPoint without shapeFlag): the raster's antialiasing factor
// belongs to the bounds of objects under the stage only; those of others are twips already.
void _Z14GetBoundingBoxN4MMgc5GCAPI5GCRefI7SObjectEEP5SRECTbbb(int obj, int *r, _Bool world, _Bool b,
                                                               _Bool c);
void air_orig_LocalToGlobalBoundingBox(void *cp, int obj, int *r, _Bool b);
int _ZNK7SObject10GetDisplayEv(int obj);

void _ZN10CorePlayer24LocalToGlobalBoundingBoxEN4MMgc5GCAPI5GCRefI7SObjectEEP5SRECTb(void *cp, int obj,
                                                                                     int *r, _Bool b) {
  // DisplayList: the root object
  int d = obj ? _ZNK7SObject10GetDisplayEv(obj) : 0, root = d ? *(int *)(d + 328) : 0, o = obj;
  while (o && o != root) {
    o = *(int *)(o + 12);  // SObject: its parent
  }
  if (obj && !o) {
    _Z14GetBoundingBoxN4MMgc5GCAPI5GCRefI7SObjectEEP5SRECTbbb(obj, r, 1, 0, 0);
  } else {
    air_orig_LocalToGlobalBoundingBox(cp, obj, r, b);
  }
}

// Floating-point matrices as Adobe's 32-bit player computes them: x87 keeps the intermediate sums and
// products wide and rounds what it stores, the sum before the conversion to twips too (AIR's ARM code rounds
// each step to float), so the last twip of a transformed point agrees. The determinant is rounded to float.
// flags 1: a..d are floats; 0: 16.16
typedef struct {
  float a, b, c, d;
  int tx, ty, flags;
} Mat;

typedef struct {
  int x, y;
} Pt;

// out of range: 0x80000000, as x86 (retarget.sh)
static inline int rnd(float v) {
  return (int)__builtin_rintf(v);
}

void air_orig_MatrixConcat(Mat *a, Mat *b, Mat *r);
_Bool air_orig_MatrixInvertTest(const Mat *m, Mat *r, void *core);
void air_orig_MatrixTransformPoint(const Mat *m, const Pt *p, Pt *r);
void air_orig_MatrixDeltaTransformPoint(const Mat *m, const Pt *p, Pt *r);

void _Z12MatrixConcatPK6MATRIXS1_PS_(Mat *p, Mat *q, Mat *r) {
  // also turns 16.16 into floats
  if (p->flags != 1 || q->flags != 1) {
    air_orig_MatrixConcat(p, q, r);
    return;
  }
  double a = p->a, b = p->b, c = p->c, d = p->d, A = q->a, B = q->b, C = q->c, D = q->d, x = p->tx, y = p->ty;
  if (b == 0 && c == 0 && B == 0 && C == 0) {
    r->tx = rnd(x * A) + q->tx;
    r->ty = rnd(y * D) + q->ty;
    r->a = a * A;
    r->b = r->c = 0;
    r->d = d * D;
  } else {
    r->tx = rnd(x * A + y * C) + q->tx;
    r->ty = rnd(y * D + x * B) + q->ty;
    r->a = a * A + b * C;
    r->b = a * B + b * D;
    r->c = c * A + d * C;
    r->d = d * D + c * B;
  }
  r->flags = 1;
}

_Bool _Z16MatrixInvertTestPK6MATRIXPS_P10CorePlayer(const Mat *m, Mat *r, void *core) {
  double a = m->a, b = m->b, c = m->c, d = m->d, x = m->tx, y = m->ty;
  float det;
  if (!(m->flags & 1) || (b == 0 && c == 0) || (det = a * d - b * c) == 0) {
    return air_orig_MatrixInvertTest(m, r, core);
  }
  float A = d / det, B = -b / det, C = -c / det, D = a / det;
  r->a = A;
  r->b = B;
  r->c = C;
  r->d = D;
  r->tx = -rnd((double)A * x + (double)C * y);
  r->ty = -rnd((double)B * x + (double)D * y);
  r->flags = 1;
  return 1;
}

void _Z20MatrixTransformPointPK6MATRIXPK6SPOINTPS2_(const Mat *m, const Pt *p, Pt *r) {
  if (!(m->flags & 1)) {
    air_orig_MatrixTransformPoint(m, p, r);
    return;
  }
  double x = p->x, y = p->y, a = m->a, b = m->b, c = m->c, d = m->d;
  r->x = rnd(c == 0 ? a * x : a * x + c * y) + m->tx;
  r->y = rnd(b == 0 ? d * y : b * x + d * y) + m->ty;
}

void _Z25MatrixDeltaTransformPointPK6MATRIXPK6SPOINTPS2_(const Mat *m, const Pt *p, Pt *r) {
  if (!(m->flags & 1)) {
    air_orig_MatrixDeltaTransformPoint(m, p, r);
    return;
  }
  double x = p->x, y = p->y, a = m->a, b = m->b, c = m->c, d = m->d;
  r->x = rnd(c == 0 ? a * x : a * x + c * y);
  r->y = rnd(b == 0 ? d * y : b * x + d * y);
}

// SObject::GetDisplay: an object under no stage belongs to the player's first display list in Flash Player,
// to none in AIR (which may have several windows), so off-stage device text measured itself 20 times too
// small and mouseX/mouseY were always 0. SObject: +152 its surface; Surface: +8 the display list; CorePlayer:
// +364 the main one.
char *_ZNK7SObject13GetCorePlayerEv(int o);

int _ZNK7SObject10GetDisplayEv(int o) {
  int s = *(int *)(o + 152), d = s ? *(int *)(s + 8) : 0;
  return d ? d : *(int *)(_ZNK7SObject13GetCorePlayerEv(o) + 364);
}

char *air_object_core(char *core, int o) {
  return core || !o ? core : _ZNK7SObject13GetCorePlayerEv(o);
}

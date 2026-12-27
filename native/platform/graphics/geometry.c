// Geometry as Flash Player has it.
#include "../../air_names.h"
#include "../fields.h"

typedef struct SObject SObject;

#define SOBJECT_SURFACE 152
#define SURFACE_DISPLAY_LIST 8

// ---- API versions. CorePlayer's (field 295) is the movie's in AIR, and always the newest in Flash Player,
// which gives localToGlobal, getBounds and the hit tests one behaviour for every SWF version.
// native/retarget/ir-patches.txt makes splayer, sobject, telesocket and urlstream read this one instead

int reflashed_newest_api = 76;  // AIR 32's kApiVersion_VM_INTERNAL, as CorePlayer's constructor sets it

int SObject_CalcSObjectVersion(SObject *object);

// GetBoundingBox and LocalToGlobalBoundingBox ask the version of the object's own movie: up to SWF 10 the
// bounds come from the objects' matrices as they are now, later ones from what was last laid out
int reflashed_bounds_api(SObject *object) {
  return SObject_CalcSObjectVersion(object) > 10 ? reflashed_newest_api : 1;
}

// ---- Objects under no stage

void *SObject_GetCorePlayer(SObject *object);
void GetBoundingBox(SObject *object, int *bounds, _Bool in_world, _Bool, _Bool);
void air_orig_LocalToGlobalBoundingBox(void *player, SObject *object, int *bounds, _Bool);

// In Flash Player they belong to the player's first display list; in AIR, which may have several windows, to
// none, so that off-stage device text measured itself 20 times too small and mouseX and mouseY were always 0
void *SObject_GetDisplay(SObject *object) {
  void *surface = FIELD(object, SOBJECT_SURFACE, void *);
  void *display_list = surface ? FIELD(surface, SURFACE_DISPLAY_LIST, void *) : NULL;
  return display_list ? display_list : FIELD(SObject_GetCorePlayer(object), PLAYER_DISPLAY_LIST, void *);
}

void *reflashed_object_core(void *player, SObject *object) {
  return player || !object ? player : SObject_GetCorePlayer(object);
}

static _Bool is_under_stage(SObject *object) {
  void *display_list = SObject_GetDisplay(object);
  SObject *root = display_list ? FIELD(display_list, DISPLAY_LIST_ROOT, SObject *) : NULL;
  while (object && object != root) {
    object = FIELD(object, SOBJECT_PARENT, SObject *);
  }
  return object != NULL;
}

// For hitTestObject and hitTestPoint without shapeFlag. The raster's antialiasing factor belongs to the
// bounds of objects under the stage only; those of others are twips already
void CorePlayer_LocalToGlobalBoundingBox(void *player, SObject *object, int *bounds, _Bool flag) {
  if (object && !is_under_stage(object)) {
    GetBoundingBox(object, bounds, 1, 0, 0);
  } else {
    air_orig_LocalToGlobalBoundingBox(player, object, bounds, flag);
  }
}

// ---- Matrices as Adobe's 32-bit player computes them: x87 keeps the intermediate sums and products wide and
// rounds what it stores, the sum before the conversion to twips too (AIR's ARM code rounds each step to
// float), so the last twip of a transformed point agrees. The determinant is rounded to float

typedef struct {
  float a, b, c, d;
  int tx, ty;
  int flags;  // HAS_FLOATS, or a to d are 16.16
} Matrix;

enum { HAS_FLOATS = 1 };

typedef struct {
  int x, y;
} Point;

void air_orig_MatrixConcat(Matrix *first, Matrix *second, Matrix *result);
_Bool air_orig_MatrixInvertTest(const Matrix *matrix, Matrix *result, void *core);
void air_orig_MatrixTransformPoint(const Matrix *matrix, const Point *point, Point *result);
void air_orig_MatrixDeltaTransformPoint(const Matrix *matrix, const Point *point, Point *result);

// 0x80000000 for what is out of range, as x86 does (native/retarget/retarget.sh)
static inline int to_twips(float value) {
  return (int)__builtin_rintf(value);
}

void MatrixConcat(Matrix *first, Matrix *second, Matrix *result) {
  if (first->flags != HAS_FLOATS || second->flags != HAS_FLOATS) {  // it also turns 16.16 into floats
    air_orig_MatrixConcat(first, second, result);
    return;
  }
  double a = first->a, b = first->b, c = first->c, d = first->d, tx = first->tx, ty = first->ty;
  double a2 = second->a, b2 = second->b, c2 = second->c, d2 = second->d;
  if (b == 0 && c == 0 && b2 == 0 && c2 == 0) {
    result->tx = to_twips(tx * a2) + second->tx;
    result->ty = to_twips(ty * d2) + second->ty;
    result->a = a * a2;
    result->b = result->c = 0;
    result->d = d * d2;
  } else {
    result->tx = to_twips(tx * a2 + ty * c2) + second->tx;
    result->ty = to_twips(ty * d2 + tx * b2) + second->ty;
    result->a = a * a2 + b * c2;
    result->b = a * b2 + b * d2;
    result->c = c * a2 + d * c2;
    result->d = d * d2 + c * b2;
  }
  result->flags = HAS_FLOATS;
}

_Bool MatrixInvertTest(const Matrix *matrix, Matrix *result, void *core) {
  double a = matrix->a, b = matrix->b, c = matrix->c, d = matrix->d, tx = matrix->tx, ty = matrix->ty;
  float determinant = a * d - b * c;
  if (!(matrix->flags & HAS_FLOATS) || (b == 0 && c == 0) || determinant == 0) {
    return air_orig_MatrixInvertTest(matrix, result, core);
  }
  Matrix inverse = {.a = d / determinant, .b = -b / determinant, .c = -c / determinant, .d = a / determinant};
  inverse.tx = -to_twips((double)inverse.a * tx + (double)inverse.c * ty);
  inverse.ty = -to_twips((double)inverse.b * tx + (double)inverse.d * ty);
  inverse.flags = HAS_FLOATS;
  *result = inverse;
  return 1;
}

static inline Point transform_without_offset(const Matrix *matrix, const Point *point) {
  double x = point->x, y = point->y, a = matrix->a, b = matrix->b, c = matrix->c, d = matrix->d;
  return (Point){
      .x = to_twips(c == 0 ? a * x : a * x + c * y),
      .y = to_twips(b == 0 ? d * y : b * x + d * y),
  };
}

void MatrixTransformPoint(const Matrix *matrix, const Point *point, Point *result) {
  if (!(matrix->flags & HAS_FLOATS)) {
    air_orig_MatrixTransformPoint(matrix, point, result);
    return;
  }
  Point transformed = transform_without_offset(matrix, point);
  result->x = transformed.x + matrix->tx;
  result->y = transformed.y + matrix->ty;
}

void MatrixDeltaTransformPoint(const Matrix *matrix, const Point *point, Point *result) {
  if (!(matrix->flags & HAS_FLOATS)) {
    air_orig_MatrixDeltaTransformPoint(matrix, point, result);
    return;
  }
  *result = transform_without_offset(matrix, point);
}

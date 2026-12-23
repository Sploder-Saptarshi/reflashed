// stage.stage3Ds: four, as in Flash Player (AIR for phones has one). A movie that uses entry 0 only has it
// draw straight into the window's framebuffer, as before. Once a context is made for another entry, each
// draws into a texture of its own (OpenGLES2Context3D's path when it doesn't use the primary framebuffer),
// and they are put in the window in their order, under the display list. native/retarget/ir-patches.txt
// renames what is wrapped here to air_orig_*.
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"

enum { N = 4 };

typedef struct {
  int32_t xmin, xmax, ymin, ymax;
} SRECT;

#define AT(p, o) (*(void **)((char *)(p) + (o)))
#define INT(p, o) (*(int *)((char *)(p) + (o)))
#define BYTE(p, o) (*(uint8_t *)((char *)(p) + (o)))
#define NONE 0x7ffffff

static void *obj[N], *plane[N];  // [0] unused: View and OpenGLES2DisplayContext hold those
static _Bool multi;  // another entry than 0 has or had a context

// ---- the Vector (coreplayer::StageNative)
void *air_orig_GetStage3DsImpl(void *sn, void *stage);
void *ClassManifestBase_lazyInitClass(void *, unsigned);
void *Stage3DClass_createInstanceProc(void *);
int ClassClosure_construct_native(void *cls, void *(*)(void *), int argc, int *argv);
void Stage3DObject_SetParentStage(void *s3, void *stage, int i);
void View_SetStage3D(void *view, int i, void *s3);

void *StageNative_GetStage3DsImpl(void *sn, void *stage) {
  // (its newVector asks for four)
  _Bool made = !AT(sn, 24);
  void *v = air_orig_GetStage3DsImpl(sn, stage);
  if (made && v) {
    for (int i = 1; i < N; i++) {
      void *cls = ClassManifestBase_lazyInitClass(AT(AT(sn, 12), 104), 435);
      int self = (int)cls | 1;
      int o = ClassClosure_construct_native(cls, Stage3DClass_createInstanceProc, 0, &self) & ~7;
      Stage3DObject_SetParentStage((void *)o, stage, i);
      ((void (**)(void *, int, int))AT(v, 0))[19](v, i, o | 1);
      View_SetStage3D(AT(AT(sn, 8), 668), i, (void *)o);
    }
  }
  return v;
}

// ---- coreplayer::View. The Vector keeps the objects; a new movie's View takes theirs back (ClearStage3Ds)
void air_orig_SetStage3D(void *, int, void *);
void air_orig_UpdateStage3Ds(void *);
void air_orig_ClearStage3Ds(void *);
void air_orig_DisposeStage3Ds(void *);
void air_orig_DispatchAllStage3DEvents(void *);
void Context3DObject_dispose(void *, _Bool);
void Stage3DObject_UpdatePlane(void *);
void Stage3DObject_DoDispatchPendingStage3DEvent(void *, void *view);

static void dispose(void *s3) {
  if (s3 && AT(s3, 80)) {
    Context3DObject_dispose(AT(s3, 80), 1);
  }
}

void *View_GetStage3D(void *v, int i) {
  return i ? obj[i & 3] : AT(v, 96);
}

void View_SetStage3D(void *v, int i, void *s3) {
  if (!i) {
    air_orig_SetStage3D(v, 0, s3);
    return;
  }
  if (obj[i] != s3) {
    void *was = obj[i];
    obj[i] = s3;
    dispose(was);
  }
}

void View_ClearStage3Ds(void *v) {
  multi = 0;
  for (int i = N - 1; i; i--) {
    void *was = obj[i];
    obj[i] = 0;
    dispose(was);
  }
  air_orig_ClearStage3Ds(v);
}

void View_DisposeStage3Ds(void *v) {
  for (int i = N - 1; i; i--) {
    dispose(obj[i]);
  }
  air_orig_DisposeStage3Ds(v);
}

// OpenGLES2DisplayContext::ReleaseGLContextResources: asks for Stage3D 0 to dispose of its context
void *reflashed_stage3d_release(void *v, int i) {
  for (int k = N - 1; k; k--) {
    dispose(obj[k]);
  }
  return AT(v, 96);
}

void View_UpdateStage3Ds(void *v) {
  air_orig_UpdateStage3Ds(v);
  if (AT(v, 44)) {
    for (int i = 1; i < N; i++) {
      if (obj[i]) {
        Stage3DObject_UpdatePlane(obj[i]);
      }
    }
  }
}

void View_DispatchAllStage3DEvents(void *v) {
  air_orig_DispatchAllStage3DEvents(v);
  for (int i = 1; i < N; i++) {
    if (AT(v, 44) && obj[i]) {
      Stage3DObject_DoDispatchPendingStage3DEvent(obj[i], v);
    }
  }
}

// CTPlayer::CreateContext3DRenderStage for entry i (platform/graphics/stage3d.c): what entry 0 has configured
// moves to a texture
void Context3DObject_configureBackBufferInternal(void *);

void reflashed_stage3d_multi(void *v, int i) {
  if (!i || multi) {
    return;
  }
  multi = 1;
  void *s3 = AT(v, 96), *c = s3 ? AT(s3, 80) : 0, *dc = AT(v, 44);
  if (dc) {
    BYTE(dc, 540) = 0;
  }
  if (!c || !AT(c, 52) || !AT(c, 108) || !INT(AT(c, 108), 0)) {
    return;
  }
  INT(AT(AT(c, 52), 496), 192) = 0;  // RenderStage::SetBackbuffer does nothing for the size it has
  Context3DObject_configureBackBufferInternal(c);
}

// ---- the display context's planes: 532 is plane 0, 528 how many there are, 540 whether plane 0 takes the
// whole window (then nothing is composited under the display list)
_Bool air_orig_SetStage3DPlane(void *, void *, int);
void air_orig_InvalidatePlanes(void *);
_Bool air_orig_RenderPlanes(void *);
_Bool air_orig_NeedsPlaneRender(void *);

void *OpenGLES2DisplayContext_GetStage3DPlane(void *c, int i) {
  return i ? plane[i & 3] : AT(c, 532);
}

_Bool OpenGLES2DisplayContext_SetStage3DPlane(void *c, void *p, int i) {
  if (!i) {
    return air_orig_SetStage3DPlane(c, p, 0);
  }
  if (i >= N) {
    return 0;
  }
  INT(c, 528) += !!p - !!plane[i];
  plane[i] = p;
  return 1;
}

static _Bool extra(void) {
  return plane[1] || plane[2] || plane[3];
}

// what the original does for plane 0, done for the others: they take its place meanwhile, and the video
// plane's is empty
static _Bool each(void *c, _Bool (*f)(void *)) {
  if (!extra()) {
    return 0;
  }
  void *zero = AT(c, 532), *video = AT(c, 508);
  _Bool r = 0;
  AT(c, 508) = 0;
  for (int i = 1; i < N; i++) {
    if (plane[i]) {
      AT(c, 532) = plane[i];
      r |= f(c);
    }
  }
  AT(c, 532) = zero;
  AT(c, 508) = video;
  return r;
}

_Bool OpenGLES2DisplayContext_RenderPlanes(void *c) {
  _Bool r = air_orig_RenderPlanes(c);
  return each(c, air_orig_RenderPlanes) | r;
}

_Bool OpenGLES2DisplayContext_NeedsPlaneRender(void *c) {
  _Bool r = air_orig_NeedsPlaneRender(c);
  return each(c, air_orig_NeedsPlaneRender) | r;
}

static _Bool invalidate(void *c) {
  air_orig_InvalidatePlanes(c);
  return 0;
}

void OpenGLES2DisplayContext_InvalidatePlanes(void *c) {
  air_orig_InvalidatePlanes(c);
  each(c, invalidate);
}

// ---- Context3D::OpenGLES2Context3D: 212 its RenderStage, 216 the display context, 220 its index, 224 lost;
// 204 its IOpenGLContext part
void *air_orig_GLContext3D_C2(void *, void *, int);
void *air_orig_GLContext3D_D2(void *);
void air_orig_GLContext3D_Detach(void *, void *);

void *Context3D_OpenGLES2Context3D_constructBase(void *t, void *c, int i) {
  air_orig_GLContext3D_C2(t, c, i);
  if (i > 0 && i < N) {
    OpenGLES2DisplayContext_SetStage3DPlane(c, t, i);
  }
  return t;
}

void *Context3D_OpenGLES2Context3D_destroyBase(void *t) {
  int i = INT(t, 220);
  void *c = AT(t, 216);
  uint8_t whole = BYTE(c, 540);
  if (i > 0 && i < N && plane[i] == t) {
    OpenGLES2DisplayContext_SetStage3DPlane(c, 0, i);
  }
  air_orig_GLContext3D_D2(t);
  if (i) {
    BYTE(c, 540) = whole;
  }
  return t;
}

void Context3D_OpenGLES2Context3D_Detach(void *t, void *rs) {
  int i = INT(t, 220);
  void *c = AT(t, 216);
  uint8_t whole = BYTE(c, 540);
  air_orig_GLContext3D_Detach(t, rs);
  if (i) {
    BYTE(c, 540) = whole;
  }
}

void Context3D_OpenGLES2Context3D_Detach_thunk(void *t, void *rs) {
  Context3D_OpenGLES2Context3D_Detach((char *)t - 204, rs);
}

_Bool Context3D_OpenGLES2Context3D_UsePrimaryDisplayContextFramebuffer(void *t) {
  return !multi && !INT(t, 220);
}

_Bool Context3D_OpenGLES2Context3D_UsePrimaryDisplayContextFramebuffer_thunk(void *t) {
  return !multi && !INT(t, 16);
}

_Bool air_orig_StartGLRendering(void *, _Bool);

_Bool Context3D_OpenGLES2Context3D_StartGLRendering(void *t, _Bool dirty) {
  // it clears what is around plane 0 in the window
  if (!multi && !INT(t, 220)) {
    return air_orig_StartGLRendering(t, dirty);
  }
  if (BYTE(t, 224) || !AT(t, 212)) {
    return 0;
  }
  if (dirty) {
    INT(AT(t, 216), 460) |= 15;
  }
  return 1;
}

// ---- DisplayList: the part of the window that shows Stage3Ds through where the movie draws nothing
_Bool Stage3DObject_IsEnabled(void *);
void Stage3DObject_GetTransformedViewPort(SRECT *, void *, void *view);

void *reflashed_stage3d_any(void *v, int i) {
  for (; i < N; i++) {
    void *o = View_GetStage3D(v, i);
    if (o && Stage3DObject_IsEnabled(o)) {
      return o;
    }
  }
  return AT(v, 96);
}

void reflashed_stage3d_ports(SRECT *r, void *first, void *view) {
  Stage3DObject_GetTransformedViewPort(r, first, view);
  for (int i = 1; i < N; i++) {
    if (obj[i] && obj[i] != first && Stage3DObject_IsEnabled(obj[i])) {
      SRECT q;
      Stage3DObject_GetTransformedViewPort(&q, obj[i], view);
      if (q.xmin == NONE) {
        continue;
      }
      if (r->xmin == NONE) {
        *r = q;
        continue;
      }
      if (q.xmin < r->xmin) {
        r->xmin = q.xmin;
      }
      if (q.xmax > r->xmax) {
        r->xmax = q.xmax;
      }
      if (q.ymin < r->ymin) {
        r->ymin = q.ymin;
      }
      if (q.ymax > r->ymax) {
        r->ymax = q.ymax;
      }
    }
  }
}

/* CorePlayer::IsValidDepthStencil(bool): any enableDepthAndStencil is accepted, as in the browser player (the
   drawable always has depth and stencil: <depthAndStencil>true</depthAndStencil> in the bundle's descriptor)
 */
_Bool CorePlayer_IsValidDepthStencil(void *self, _Bool want) {
  (void)self;
  (void)want;
  return 1;
}

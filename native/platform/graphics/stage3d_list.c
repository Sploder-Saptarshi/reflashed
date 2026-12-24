// stage.stage3Ds: four, as in Flash Player (AIR for phones has one). A movie that uses entry 0 only has it
// draw straight into the window's framebuffer, as before. Once a context is made for another entry, each
// draws into a texture of its own (OpenGLES2Context3D's path when it doesn't use the primary framebuffer),
// and they are put in the window in their order, under the display list. native/retarget/ir-patches.txt
// renames what is wrapped here to air_orig_*.
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"
#include "../fields.h"

enum { STAGES = 4 };

typedef struct {
  int32_t xmin, xmax, ymin, ymax;
} SRECT;

enum { NONE = 0x7ffffff };  // xmin of an empty SRECT

// StageNative
#define STAGE_DISPLAY_LIST 8
#define STAGE_VTABLE 12
#define STAGE_VECTOR 24  // stage3Ds, once it was asked for
#define VTABLE_CLASSES 104  // where its classes are made
#define DISPLAY_LIST_VIEW 668

enum { STAGE3D_CLASS = 435, VECTOR_SET = 19 };  // a class's number; a virtual function of the Vector

// View
#define VIEW_DISPLAY_CONTEXT 44
#define VIEW_STAGE3D 96  // entry 0
// Stage3DObject, Context3DObject
#define STAGE3D_CONTEXT 80
#define CONTEXT_STAGE 52
#define CONTEXT_BACK_BUFFER 108  // its first word: 0 before configureBackBuffer
#define RENDER_STAGE_BUFFER 496
#define BUFFER_SIZE 192
// OpenGLES2DisplayContext
#define DIRTY_STATES 460

enum { ALL_STATES = 15 };

#define VIDEO_PLANE 508
#define PLANE_COUNT 528
#define PLANE_0 532
#define TAKES_WHOLE_WINDOW 540  // plane 0 does: then nothing is composited under the display list
// Context3D::OpenGLES2Context3D
#define GL_INTERFACE 204  // its IOpenGLContext part, which the thunks are given
#define GL_RENDER_STAGE 212
#define GL_DISPLAY_CONTEXT 216
#define GL_INDEX 220  // of its Stage3D
#define GL_LOST 224

static void *stage3ds[STAGES], *planes[STAGES];  // [0] unused: View and OpenGLES2DisplayContext hold those
static _Bool several;  // another entry than 0 has or had a context

// ---- the Vector (coreplayer::StageNative)
void *air_orig_GetStage3DsImpl(void *stage_native, void *stage);
void *ClassManifestBase_lazyInitClass(void *, unsigned);
void *Stage3DClass_createInstanceProc(void *);
int ClassClosure_construct_native(void *class, void *(*)(void *), int argc, int *argv);
void Stage3DObject_SetParentStage(void *stage3d, void *stage, int i);
void View_SetStage3D(void *view, int i, void *stage3d);

void *StageNative_GetStage3DsImpl(void *stage_native, void *stage) {
  // (its newVector asks for four)
  _Bool made = !FIELD(stage_native, STAGE_VECTOR, void *);
  void *vector = air_orig_GetStage3DsImpl(stage_native, stage);
  if (made && vector) {
    for (int i = 1; i < STAGES; i++) {
      void *class = ClassManifestBase_lazyInitClass(
          FIELD(FIELD(stage_native, STAGE_VTABLE, void *), VTABLE_CLASSES, void *), STAGE3D_CLASS);
      int self = (int)class | 1;
      int o = ClassClosure_construct_native(class, Stage3DClass_createInstanceProc, 0, &self) & ~7;
      Stage3DObject_SetParentStage((void *)o, stage, i);
      ((void (**)(void *, int, int))FIELD(vector, 0, void *))[VECTOR_SET](vector, i, o | 1);
      View_SetStage3D(FIELD(FIELD(stage_native, STAGE_DISPLAY_LIST, void *), DISPLAY_LIST_VIEW, void *), i,
                      (void *)o);
    }
  }
  return vector;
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

static void dispose_context(void *stage3d) {
  if (stage3d && FIELD(stage3d, STAGE3D_CONTEXT, void *)) {
    Context3DObject_dispose(FIELD(stage3d, STAGE3D_CONTEXT, void *), 1);
  }
}

void *View_GetStage3D(void *view, int i) {
  return i ? stage3ds[i & 3] : FIELD(view, VIEW_STAGE3D, void *);
}

void View_SetStage3D(void *view, int i, void *stage3d) {
  if (!i) {
    air_orig_SetStage3D(view, 0, stage3d);
    return;
  }
  if (stage3ds[i] != stage3d) {
    void *was = stage3ds[i];
    stage3ds[i] = stage3d;
    dispose_context(was);
  }
}

void View_ClearStage3Ds(void *view) {
  several = 0;
  for (int i = STAGES - 1; i; i--) {
    void *was = stage3ds[i];
    stage3ds[i] = 0;
    dispose_context(was);
  }
  air_orig_ClearStage3Ds(view);
}

void View_DisposeStage3Ds(void *view) {
  for (int i = STAGES - 1; i; i--) {
    dispose_context(stage3ds[i]);
  }
  air_orig_DisposeStage3Ds(view);
}

// OpenGLES2DisplayContext::ReleaseGLContextResources: asks for Stage3D 0 to dispose of its context
void *reflashed_stage3d_release(void *view, int i) {
  for (int k = STAGES - 1; k; k--) {
    dispose_context(stage3ds[k]);
  }
  return FIELD(view, VIEW_STAGE3D, void *);
}

void View_UpdateStage3Ds(void *view) {
  air_orig_UpdateStage3Ds(view);
  if (FIELD(view, VIEW_DISPLAY_CONTEXT, void *)) {
    for (int i = 1; i < STAGES; i++) {
      if (stage3ds[i]) {
        Stage3DObject_UpdatePlane(stage3ds[i]);
      }
    }
  }
}

void View_DispatchAllStage3DEvents(void *view) {
  air_orig_DispatchAllStage3DEvents(view);
  for (int i = 1; i < STAGES; i++) {
    if (FIELD(view, VIEW_DISPLAY_CONTEXT, void *) && stage3ds[i]) {
      Stage3DObject_DoDispatchPendingStage3DEvent(stage3ds[i], view);
    }
  }
}

// CTPlayer::CreateContext3DRenderStage for entry i (platform/graphics/stage3d.c): what entry 0 has
// configured moves to a texture
void Context3DObject_configureBackBufferInternal(void *);

void reflashed_stage3d_multi(void *view, int i) {
  if (!i || several) {
    return;
  }
  several = 1;
  void *stage3d = FIELD(view, VIEW_STAGE3D, void *),
       *context = stage3d ? FIELD(stage3d, STAGE3D_CONTEXT, void *) : 0,
       *display_context = FIELD(view, VIEW_DISPLAY_CONTEXT, void *);
  if (display_context) {
    FIELD(display_context, TAKES_WHOLE_WINDOW, uint8_t) = 0;
  }
  if (!context || !FIELD(context, CONTEXT_STAGE, void *) || !FIELD(context, CONTEXT_BACK_BUFFER, void *) ||
      !FIELD(FIELD(context, CONTEXT_BACK_BUFFER, void *), 0, int)) {
    return;
  }
  FIELD(FIELD(FIELD(context, CONTEXT_STAGE, void *), RENDER_STAGE_BUFFER, void *), BUFFER_SIZE,
        int) = 0;  // RenderStage::SetBackbuffer does nothing for the size it has
  Context3DObject_configureBackBufferInternal(context);
}

// ---- the display context's planes
_Bool air_orig_SetStage3DPlane(void *, void *, int);
void air_orig_InvalidatePlanes(void *);
_Bool air_orig_RenderPlanes(void *);
_Bool air_orig_NeedsPlaneRender(void *);

void *OpenGLES2DisplayContext_GetStage3DPlane(void *display_context, int i) {
  return i ? planes[i & 3] : FIELD(display_context, PLANE_0, void *);
}

_Bool OpenGLES2DisplayContext_SetStage3DPlane(void *display_context, void *new_plane, int i) {
  if (!i) {
    return air_orig_SetStage3DPlane(display_context, new_plane, 0);
  }
  if (i >= STAGES) {
    return 0;
  }
  FIELD(display_context, PLANE_COUNT, int) += !!new_plane - !!planes[i];
  planes[i] = new_plane;
  return 1;
}

static _Bool has_more_planes(void) {
  return planes[1] || planes[2] || planes[3];
}

// what the original does for plane 0, done for the others: they take its place meanwhile, and the video
// plane's is empty
static _Bool for_other_planes(void *display_context, _Bool (*function)(void *)) {
  if (!has_more_planes()) {
    return 0;
  }
  void *zero = FIELD(display_context, PLANE_0, void *), *video = FIELD(display_context, VIDEO_PLANE, void *);
  _Bool result = 0;
  FIELD(display_context, VIDEO_PLANE, void *) = 0;
  for (int i = 1; i < STAGES; i++) {
    if (planes[i]) {
      FIELD(display_context, PLANE_0, void *) = planes[i];
      result |= function(display_context);
    }
  }
  FIELD(display_context, PLANE_0, void *) = zero;
  FIELD(display_context, VIDEO_PLANE, void *) = video;
  return result;
}

_Bool OpenGLES2DisplayContext_RenderPlanes(void *display_context) {
  _Bool result = air_orig_RenderPlanes(display_context);
  return for_other_planes(display_context, air_orig_RenderPlanes) | result;
}

_Bool OpenGLES2DisplayContext_NeedsPlaneRender(void *display_context) {
  _Bool result = air_orig_NeedsPlaneRender(display_context);
  return for_other_planes(display_context, air_orig_NeedsPlaneRender) | result;
}

static _Bool invalidate(void *display_context) {
  air_orig_InvalidatePlanes(display_context);
  return 0;
}

void OpenGLES2DisplayContext_InvalidatePlanes(void *display_context) {
  air_orig_InvalidatePlanes(display_context);
  for_other_planes(display_context, invalidate);
}

// ---- Context3D::OpenGLES2Context3D
void *air_orig_GLContext3D_C2(void *, void *, int);
void *air_orig_GLContext3D_D2(void *);
void air_orig_GLContext3D_Detach(void *, void *);

void *Context3D_OpenGLES2Context3D_constructBase(void *context, void *display_context, int i) {
  air_orig_GLContext3D_C2(context, display_context, i);
  if (i > 0 && i < STAGES) {
    OpenGLES2DisplayContext_SetStage3DPlane(display_context, context, i);
  }
  return context;
}

void *Context3D_OpenGLES2Context3D_destroyBase(void *context) {
  int i = FIELD(context, GL_INDEX, int);
  void *display_context = FIELD(context, GL_DISPLAY_CONTEXT, void *);
  uint8_t whole = FIELD(display_context, TAKES_WHOLE_WINDOW, uint8_t);
  if (i > 0 && i < STAGES && planes[i] == context) {
    OpenGLES2DisplayContext_SetStage3DPlane(display_context, 0, i);
  }
  air_orig_GLContext3D_D2(context);
  if (i) {
    FIELD(display_context, TAKES_WHOLE_WINDOW, uint8_t) = whole;
  }
  return context;
}

void Context3D_OpenGLES2Context3D_Detach(void *context, void *render_stage) {
  int i = FIELD(context, GL_INDEX, int);
  void *display_context = FIELD(context, GL_DISPLAY_CONTEXT, void *);
  uint8_t whole = FIELD(display_context, TAKES_WHOLE_WINDOW, uint8_t);
  air_orig_GLContext3D_Detach(context, render_stage);
  if (i) {
    FIELD(display_context, TAKES_WHOLE_WINDOW, uint8_t) = whole;
  }
}

void Context3D_OpenGLES2Context3D_Detach_thunk(void *context, void *render_stage) {
  Context3D_OpenGLES2Context3D_Detach((char *)context - GL_INTERFACE, render_stage);
}

_Bool Context3D_OpenGLES2Context3D_UsePrimaryDisplayContextFramebuffer(void *context) {
  return !several && !FIELD(context, GL_INDEX, int);
}

_Bool Context3D_OpenGLES2Context3D_UsePrimaryDisplayContextFramebuffer_thunk(void *context) {
  return !several && !FIELD(context, GL_INDEX - GL_INTERFACE, int);
}

_Bool air_orig_StartGLRendering(void *, _Bool);

_Bool Context3D_OpenGLES2Context3D_StartGLRendering(void *context, _Bool dirty) {
  // it clears what is around plane 0 in the window
  if (!several && !FIELD(context, GL_INDEX, int)) {
    return air_orig_StartGLRendering(context, dirty);
  }
  if (FIELD(context, GL_LOST, uint8_t) || !FIELD(context, GL_RENDER_STAGE, void *)) {
    return 0;
  }
  if (dirty) {
    FIELD(FIELD(context, GL_DISPLAY_CONTEXT, void *), DIRTY_STATES, int) |= ALL_STATES;
  }
  return 1;
}

// ---- DisplayList: the part of the window that shows Stage3Ds through where the movie draws nothing
_Bool Stage3DObject_IsEnabled(void *);
void Stage3DObject_GetTransformedViewPort(SRECT *, void *, void *view);

void *reflashed_stage3d_any(void *view, int i) {
  for (; i < STAGES; i++) {
    void *stage3d = View_GetStage3D(view, i);
    if (stage3d && Stage3DObject_IsEnabled(stage3d)) {
      return stage3d;
    }
  }
  return FIELD(view, VIEW_STAGE3D, void *);
}

void reflashed_stage3d_ports(SRECT *all, void *first, void *view) {
  Stage3DObject_GetTransformedViewPort(all, first, view);
  for (int i = 1; i < STAGES; i++) {
    if (stage3ds[i] && stage3ds[i] != first && Stage3DObject_IsEnabled(stage3ds[i])) {
      SRECT one;
      Stage3DObject_GetTransformedViewPort(&one, stage3ds[i], view);
      if (one.xmin == NONE) {
        continue;
      }
      if (all->xmin == NONE) {
        *all = one;
        continue;
      }
      if (one.xmin < all->xmin) {
        all->xmin = one.xmin;
      }
      if (one.xmax > all->xmax) {
        all->xmax = one.xmax;
      }
      if (one.ymin < all->ymin) {
        all->ymin = one.ymin;
      }
      if (one.ymax > all->ymax) {
        all->ymax = one.ymax;
      }
    }
  }
}

// CorePlayer::IsValidDepthStencil: any enableDepthAndStencil is accepted, as in the browser player (the
// drawable always has depth and stencil: <depthAndStencil>true</depthAndStencil> in the bundle's descriptor)
_Bool CorePlayer_IsValidDepthStencil(void *self, _Bool want) {
  (void)self;
  (void)want;
  return 1;
}

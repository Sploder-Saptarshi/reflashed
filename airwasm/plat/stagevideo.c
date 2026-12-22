/* StageVideo composited by software, as desktop Flash does it in a window: up to 8 planes (CPUVideoPlane) under the display
 * list. iOS's code is the same but for one plane: View has a single m_softwarePlanes entry and the display list draws just that. */
#include <stdint.h>
#define PLANES 8
#define VIEW(dl) (*(uint8_t **)((uint8_t *)(dl) + 668))      /* DisplayList::m_view */
#define PLANE(view) (*(void **)((view) + 92))                /* View's software plane */

void air_orig_AddStageVideoSWFallbacks(void *dl);
static void *planes[PLANES];

/* "not a plane of the GPU's": View::UpdateStageVideos then keeps the first one itself */
_Bool _ZN23OpenGLES2DisplayContext8SetPlaneEP11IVideoPlanei(void *cx, void *plane, int i) {
    if (i >= 0 && i < PLANES) planes[i] = plane;
    return 0;
}

/* CheckUpdate and UpdateScreen: a plane with a new frame (IVideoPlane::NeedsRender) is drawn again; iOS's code did the first one */
typedef struct { int32_t x0, x1, y0, y1; } srect;
#define EMPTY 0x7ffffff
void _ZN11DisplayList14InvalidateRectEPK5SRECT(void *dl, const srect *r);
int _ZN11DisplayList20GetScreenUpdateRectsEP5SRECT(void *dl, srect *r);
int fw_stagevideo_rects(void *dl, srect *out) {
    int scale = (*(int32_t **)((uint8_t *)dl + 640))[72 / 4];     /* the raster's anti-aliasing */
    for (int i = 1; i < PLANES; i++) {
        uint8_t *p = planes[i];
        if (!p || !p[184]) continue;
        srect r = *(srect *)(p + 76);                             /* where it goes on the screen */
        if (r.x0 != EMPTY) {
            r.x0 *= scale; r.x1 *= scale; r.y0 *= scale; r.y1 *= scale;
            if (r.x0 > r.x1 || r.y0 > r.y1) r = (srect){ EMPTY, EMPTY, EMPTY, EMPTY };
        }
        _ZN11DisplayList14InvalidateRectEPK5SRECT(dl, &r);
    }
    return _ZN11DisplayList20GetScreenUpdateRectsEP5SRECT(dl, out);
}

void _ZN11DisplayList24AddStageVideoSWFallbacksEv(void *dl) {
    uint8_t *view = VIEW(dl);
    void *first = PLANE(view);
    for (int i = 0; i < PLANES; i++) {
        PLANE(view) = i ? planes[i] : first;
        if (PLANE(view)) air_orig_AddStageVideoSWFallbacks(dl);
    }
    PLANE(view) = first;
}

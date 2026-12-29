// The helper threads and AIR's BackgroundThread on them (helpers.h). Nothing here is in the other builds.
//
// AIR splits its work by itself: BackgroundThreadManager::GetAvailableThreads gives as many BackgroundThreads
// as there are processors but one, DispatchJob starts a job on each, the caller does the last part and calls
// WaitForCompletion for each. Here a BackgroundThread is only a job's place in a list, from which any helper
// takes the next. The page's thread may not sleep (Atomics.wait throws there). It takes back a job that no
// helper has begun, so nothing is ever late because a helper is, or has not started, or could not; for one
// that has begun it spins.
#include "helpers.h"

#ifdef REFLASHED_THREADS

#  include "../../air_names.h"
#  include "../fields.h"
#  include "../graphics/canvas.h"

void *malloc(unsigned long size);
void prepare_radial_gradients(void);

int jobs_in_flight;
uintptr_t helper_stacks;

static int processors = 1;

typedef enum { FREE, WAITING, RUNNING, DONE, FAILED } JobState;

// The jobs of all BackgroundThreadManagers together. They are not in the BackgroundThreads, which
// ActionScript's workers take with them when they end: a helper may look at a job at any time
typedef struct {
  volatile int32_t state;  // the page's thread changes all but WAITING and RUNNING, and only then the rest
  int task;
  void *argument;
} Job;

enum { MOST_JOBS = 16 };

static Job jobs[MOST_JOBS];
static volatile int32_t news;  // counts the jobs, for helpers to wait for the next

// AIR's, 328 bytes. Its TSafeThread is not used here
typedef struct {
  char unused[320];
  Job *job;
  _Bool is_busy, is_available;
} BackgroundThread;

_Static_assert(offsetof(BackgroundThread, is_busy) == 324, "BackgroundThread's layout");

static volatile int32_t has_helper_failed;

static _Bool change(volatile int32_t *word, int32_t from, int32_t to) {
  return __atomic_compare_exchange_n(word, &from, to, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

static int32_t get(volatile int32_t *word) {
  return __atomic_load_n(word, __ATOMIC_SEQ_CST);
}

void pause_while(volatile int32_t *word, int32_t value) {
  for (int i = 0; i < 200; i++) {
    if (get(word) != value) {
      return;
    }
  }
  if (helper_index()) {
    __builtin_wasm_memory_atomic_wait32((int32_t *)word, value, 50000);
  } else if (get(&has_helper_failed)) {
    // it may have been the one that would have changed it
    __builtin_trap();
  }
}

// ---- The work of a job: BGThreadFunc's

enum {
  PAINT_BAND = 1,
  FILTER_BAND = 2,
  TRANSFORM_COLORS = 3,
  COPY_PIXELS = 4,
  CONVERT_VIDEO = 6,
  OUR_ROWS = 100
};

typedef struct {
  RowsWork *work;
  void *context;
  uint32_t first, end;
} RowsJob;

typedef struct {
  char raster[396];
  int first_y, start_y, end_y;
} RasterBand;

typedef struct {
  int left, right, top, bottom;
} Rect;

typedef struct {
  void *filter, *source;
  Rect source_rect;
  void *target;
  Rect target_rect, clip;
  double *scale;
  void *background;
  Rect background_rect;
} FilterBand;

typedef int PerformFilterThread(void *, void *, Rect *, void *, Rect *, Rect *, double *, void *, Rect *);

typedef struct {
  void *canvas;
  Rect rect;
  int transform[5];
} ColorBand;

typedef struct {
  void *helper, *source;
  Rect source_rect, target_rect;
  void *target;
  Rect clip;
  _Bool flags[2];
} PixelBand;

typedef struct {
  void *pixels;
  int pitch, width;
  void *planes;
  unsigned first, end;
} VideoBand;

void CRaster_PaintBitsThread(void *raster, int first_y, int start_y, int end_y);
void PerformColorTransformThread(void *canvas, const void *rect, const void *transform);
void PixelBlitThread(void *helper, void *source, const Rect *, Rect *, void *target, const Rect *, int, int);
void YUVtoRGBThread(void *pixels, int pitch, int width, void *planes, unsigned first, unsigned end);

// AIR makes bands of any number of rows. Two rows share their colours, and the conversion counts from the
// band's first: that has to be an even one. The band before writes that row too, the same
void air_orig_YUVtoRGBThread(void *pixels, int pitch, int width, void *planes, unsigned first, unsigned end);

void YUVtoRGBThread(void *pixels, int pitch, int width, void *planes, unsigned first, unsigned end) {
  air_orig_YUVtoRGBThread(pixels, pitch, width, planes, first & ~1u, end);
}

static void run_job(Job *job) {
  void *argument = job->argument;
  switch (job->task) {
  case PAINT_BAND: {
    RasterBand *band = argument;
    CRaster_PaintBitsThread(band, band->first_y, band->start_y, band->end_y);
    break;
  }
  case FILTER_BAND: {
    FilterBand *band = argument;
    PerformFilterThread *perform = (*(PerformFilterThread ***)band->filter)[9];
    perform(band->filter, band->source, &band->source_rect, band->target, &band->target_rect, &band->clip,
            band->scale, band->background, &band->background_rect);
    break;
  }
  case TRANSFORM_COLORS: {
    ColorBand *band = argument;
    PerformColorTransformThread(band->canvas, &band->rect, band->transform);
    break;
  }
  case COPY_PIXELS: {
    PixelBand *band = argument;
    PixelBlitThread(band->helper, band->source, &band->source_rect, &band->target_rect, band->target,
                    &band->clip, band->flags[0], band->flags[1]);
    break;
  }
  case CONVERT_VIDEO: {
    VideoBand *band = argument;
    YUVtoRGBThread(band->pixels, band->pitch, band->width, band->planes, band->first, band->end);
    break;
  }
  case OUR_ROWS: {
    RowsJob *rows = argument;
    rows->work(rows->context, rows->first, rows->end);
    break;
  }
  default:
    // a task that threads.txt should have kept from here
    __builtin_trap();
  }
}

// ---- A helper's side

// Which job each helper is in, for reflashed_helper_failed
static Job *current_job[THREAD_COUNT];

static Job *next_job(void) {
  for (Job *job = jobs; job < jobs + MOST_JOBS; job++) {
    if (get(&job->state) == WAITING && change(&job->state, WAITING, RUNNING)) {
      return job;
    }
  }
  return 0;
}

// How often a helper looks for another job before it sleeps, some 50 us: bands come in groups
enum { LOOKS = 2000 };

// How many jobs the helpers have done: the page's thread can always be first
static volatile int32_t jobs_done;

int reflashed_helper_jobs(void) {
  return get(&jobs_done);
}

// The worker's loop. It never returns
void reflashed_helper_main(void) {
  for (;;) {
    int32_t seen = get(&news);
    Job *job = next_job();
    if (job) {
      current_job[helper_index()] = job;
      run_job(job);
      __atomic_add_fetch(&jobs_done, 1, __ATOMIC_SEQ_CST);
      __atomic_store_n(&job->state, DONE, __ATOMIC_SEQ_CST);
      continue;
    }
    int looks = 0;
    while (looks < LOOKS && get(&news) == seen) {
      looks++;
    }
    if (looks == LOOKS) {
      __builtin_wasm_memory_atomic_wait32((int32_t *)&news, seen, -1);
    }
  }
}

// The worker caught a trap or an exception, and ends
void reflashed_helper_failed(void) {
  Job *job = current_job[helper_index()];
  if (job) {
    __atomic_store_n(&has_helper_failed, 1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&job->state, FAILED, __ATOMIC_SEQ_CST);
  }
}

// ---- The page's side

// Before main(): that there will be `count` helpers. Returns their stacks, of HELPER_STACK bytes each
uintptr_t reflashed_expect_helpers(int count) {
  if (count > MOST_HELPERS) {
    count = MOST_HELPERS;
  }
  uintptr_t stacks = (uintptr_t)malloc(MOST_HELPERS * HELPER_STACK + 15);
  if (!stacks || count < 1) {
    return 0;
  }
  // what is otherwise made at its first use
  prepare_radial_gradients();
  processors = count + 1;
  return helper_stacks = (stacks + 15) & ~15u;
}

// What AIR's painting and filters count as processors (retarget/threads.txt); the rest of it still finds one
int reflashed_processors(void) {
  return processors;
}

// ---- A bitmap's pixels, which AIR unpacks for whoever paints it and drops after the last
//
// It counts them without a lock, and bands of a picture share bitmaps: a lost count drops pixels that another
// band is reading. A painter that finds them dropped unpacks them again, which can drop other bitmaps from
// AIR's cache. Either way AIR then aborts on its check of a pointer

void air_orig_LockBits(void *bitmap, _Bool all);
void air_orig_UnlockBits(void *bitmap);
void air_orig_Restore(void *bitmap);

static volatile int32_t bits_lock;

// Whether this call took the lock: one inside another leaves it to the outer
static _Bool lock_bits(void) {
  if (!jobs_in_flight || get(&bits_lock) == lock_owner()) {
    return 0;
  }
  lock_word(&bits_lock);
  return 1;
}

void SBitmapCore_LockBits(void *bitmap, _Bool all) {
  _Bool is_ours = lock_bits();
  air_orig_LockBits(bitmap, all);
  if (is_ours) {
    unlock_word(&bits_lock);
  }
}

void SBitmapCore_UnlockBits(void *bitmap) {
  _Bool is_ours = lock_bits();
  air_orig_UnlockBits(bitmap);
  if (is_ours) {
    unlock_word(&bits_lock);
  }
}

// AIR calls Restore for every pixel that it samples from a smoothed bitmap: with the lock taken each time,
// the bands painted such a picture hardly faster than one thread. A thread takes it once for a bitmap and a
// job, which also shows it what the thread that unpacked the pixels wrote; after that it goes without while
// Restore would change nothing
#  define PIXELS 12  // SBitmapCore: the pixels as unpacked, then as the painters read them, each with a check
#  define READABLE_PIXELS 20
#  define LOCK_COUNT 64
#  define CACHE_ITEM 72  // that can unpack the pixels again
#  define KEEPS_READABLE_PIXELS 121

enum { KNOWN_BITMAPS = 8 };

typedef struct {
  const void *bitmap;
  int32_t job;
} Known;

static Known known[THREAD_COUNT][KNOWN_BITMAPS];

// As Restore does: it unpacks only pixels that are gone and that a cache item still has, and otherwise only
// copies where they are for the painters of a locked bitmap. (Many sampled bitmaps have neither)
static _Bool is_restored(const void *bitmap) {
  const uint32_t pixels = FIELD(bitmap, PIXELS, uint32_t);
  return (pixels || !FIELD(bitmap, CACHE_ITEM, uint32_t)) &&
         (FIELD(bitmap, KEEPS_READABLE_PIXELS, uint8_t) || !FIELD(bitmap, LOCK_COUNT, int32_t) ||
          FIELD(bitmap, READABLE_PIXELS, uint32_t) == pixels);
}

void SBitmapCore_Restore(void *bitmap) {
  if (!jobs_in_flight) {
    air_orig_Restore(bitmap);
    return;
  }
  Known *seen = &known[helper_index()][(uintptr_t)bitmap >> 4 & (KNOWN_BITMAPS - 1)];
  const int32_t job = get(&news);
  if (seen->bitmap == bitmap && seen->job == job && is_restored(bitmap)) {
    return;
  }
  _Bool is_ours = lock_bits();
  air_orig_Restore(bitmap);
  if (is_ours) {
    unlock_word(&bits_lock);
  }
  *seen = (Known){bitmap, job};
}

// Source and target may be the same bitmap (BitmapData.scroll, a filter on its own bitmap). One thread copies
// in an order that is right for that, several overwrite what the others still have to read
static _Bool share_pixels(Canvas *a, Canvas *b) {
  static const SRect corner = {0, 1, 0, 1};
  int stride;
  if (a == b) {
    return 1;
  }
  char *pixels = CalcStartOffset(a, &corner, &stride);
  return pixels && pixels == CalcStartOffset(b, &corner, &stride);
}

_Bool reflashed_may_filter_in_bands(Canvas *source, Canvas *target) {
  return !share_pixels(source, target);
}

#  define DISPLACEMENT_MAP 40  // DisplacementMapFilter: a SurfaceImage
#  define SURFACE_CANVAS 256  // SurfaceImage
#  define SURFACE_SCALED_CANVAS 260

_Bool reflashed_may_displace_in_bands(void *filter, Canvas *source, Canvas *target) {
  void *map = FIELD(filter, DISPLACEMENT_MAP, void *);
  Canvas *canvas = map ? FIELD(map, SURFACE_CANVAS, Canvas *) : 0;
  Canvas *scaled = map ? FIELD(map, SURFACE_SCALED_CANVAS, Canvas *) : 0;
  return !share_pixels(source, target) && !(canvas && share_pixels(canvas, target)) &&
         !(scaled && share_pixels(scaled, target));
}

#  define BITMAP_HELPER_CANVAS 12

// `alphas` is the bitmap that BitmapData.copyPixels takes the alpha from, if any
_Bool reflashed_may_copy_in_bands(void *source, Canvas *target, Canvas *alphas) {
  Canvas *canvas = FIELD(source, BITMAP_HELPER_CANVAS, Canvas *);
  return canvas && !share_pixels(canvas, target) && !(alphas && share_pixels(alphas, target));
}

// BackgroundThreadManager::GetAvailableThreads, for work that helpers do not do
int reflashed_no_threads(void *manager, int most, BackgroundThread **threads, _Bool all) {
  (void)manager, (void)most, (void)threads, (void)all;
  return 0;
}

void *BackgroundThread_constructBase(BackgroundThread *thread) {
  *thread = (BackgroundThread){.is_available = 1};
  return thread;
}

void *BackgroundThread_construct(BackgroundThread *thread) {
  return BackgroundThread_constructBase(thread);
}

// Its jobs are done: whoever starts one waits for it
void *BackgroundThread_destroyBase(BackgroundThread *thread) {
  return thread;
}

void *BackgroundThread_destroy(BackgroundThread *thread) {
  return thread;
}

void BackgroundThread_DispatchJob(BackgroundThread *thread, int task, void *argument) {
  for (Job *job = jobs; job < jobs + MOST_JOBS; job++) {
    if (job->state == FREE) {
      job->task = task;
      job->argument = argument;
      thread->job = job;
      jobs_in_flight++;
      __atomic_store_n(&job->state, WAITING, __ATOMIC_SEQ_CST);
      __atomic_add_fetch(&news, 1, __ATOMIC_SEQ_CST);
      __builtin_wasm_memory_atomic_notify((int32_t *)&news, 1);
      return;
    }
  }
  run_job(&(Job){.task = task, .argument = argument});
}

void BackgroundThread_WaitForCompletion(BackgroundThread *thread) {
  Job *job = thread->job;
  if (job) {
    if (change(&job->state, WAITING, RUNNING)) {
      run_job(job);
    } else {
      while (get(&job->state) == RUNNING) {
      }
      if (get(&job->state) == FAILED) {
        __builtin_trap();
      }
    }
    job->state = FREE;
    thread->job = 0;
    jobs_in_flight--;

    // A helper may have made the memory larger. This has the browser tell the page's side
    static unsigned long pages;
    if (pages != __builtin_wasm_memory_size(0)) {
      __builtin_wasm_memory_grow(0, 0);
      pages = __builtin_wasm_memory_size(0);
    }
  }
  thread->is_busy = 0;
  thread->is_available = 1;
}

// ---- Our own work

enum { LEAST_PIXELS = 5000 };  // as AIR for its painting

void in_bands(RowsWork *work, void *context, uint32_t rows, uint32_t multiple, uint64_t pixels) {
  RowsJob parts[MOST_HELPERS];
  BackgroundThread threads[MOST_HELPERS];
  uint32_t height = (rows / processors + multiple - 1) / multiple * multiple, first = 0;
  int count = 0;
  // A band of AIR's does its own work alone
  if (processors > 1 && !jobs_in_flight && !helper_index() && pixels >= LEAST_PIXELS && height) {
    for (; count < processors - 1 && rows - first > height; first += height, count++) {
      parts[count] = (RowsJob){work, context, first, first + height};
      threads[count].job = 0;
      BackgroundThread_DispatchJob(&threads[count], OUR_ROWS, &parts[count]);
    }
  }
  work(context, first, rows);
  for (int i = 0; i < count; i++) {
    BackgroundThread_WaitForCompletion(&threads[i]);
  }
}

#endif

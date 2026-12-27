# Graphics and speed

Pixels that equal Adobe's, and what made drawing fast.

## The blur crash; where the time went; memory

**BlurFilter crash.** 18 rasterizer functions are grafted from the arm64 slice (their armv7 asm has no port). Their
Hardened<int> checksums read `avmSecrets` as i64 entry 57; armv7 code uses i32 entry 49, so every check in the grafted
CompositeFastBitmapSlab failed (abort through OutOfMemoryShutdown) as soon as a cached bitmap (a filter) was drawn.
AsmFix/arm64_bodies.cpp maps the arm64 entries to armv7 ones (matched by use counts across both slices: 57->49,
287->236, 338->676, 475->156) and loads them as i32.

**Speed.** (1) glGetError is a synchronous GPU round trip (5.6% of a software-rendered frame): answered 0 unless
`?glerrors`. (2) Apple built the bitcode -Os for armv7: retarget.sh now strips optsize/minsize and runs LLVM's O2 for
wasm32 with SIMD128 (AIR_OPT, default O2) before gc-spill; +4% size. (3) AsmFix pinned gUseNEON to 0, so no NEON path of
the rasterizer ever ran (and BuildRenderTables, grafted from arm64, never set it). Now only functions whose NEON path
has unported asm, calls an asm-only routine or an intrinsic lowerNeon lacks are pinned; the rest keep the flag (on) and
run their NEON code as SIMD128 (AIR_NEON, default 1). vqdmulh on 8 x i16 lowers to i32x4 multiplies and
i16x8.narrow_i32x4_s. Release: release.sh (wasm-opt -O3 + brotli): 15.8 MB -> 12.0 MB, 2.6 MB brotli.

| (Chromium, SwiftShader, medians of 3)         | -Os (before)                | O2 + NEON           |
| --------------------------------------------- | --------------------------- | ------------------- |
| render.swf (640x480 software raster) ms/frame | 27.5 (29.4 with glGetError) | 23.9                |
| rainbow.swf (1080x1080, 3D bitmaps) ms/frame  | 46.9                        | 38.5-40.8           |
| jitbench until green, jit / interpreter       | 1413 / 5337 ms              | 1147-1301 / 4968 ms |
| perf.swf ms/frame                             | 1.04 (2.26 with glGetError) | 0.96                |
| sm64 in game                                  | 60 fps, 3.2 ms/frame busy   |                     |

Timings on this machine vary by about 20% from run to run.

**Memory.** airtest MEMLOG: memchurn (4-8 MB BitmapData/ByteArray per frame), render and sm64 over 60 s: wasm memory
flat (128, 128, 211 MB), JS heap flat; System.totalMemory steady at 7.4 MB in memchurn.

## 3D bitmaps

**3D bitmaps (3d rainbow is so awesome 3.swf, 1080x1080, four fl.motion 3D planes).** 68% of a frame was
CRaster::Blt32Perspective, running the plain C path: about 2.9 million blitted pixels a frame (the planes' cached
bitmaps are 2115 px wide and about 70% transparent; Flash Player blits the same spans) at 11 ns a pixel.

- retarget.sh exported AIR_NEON=1 after the first opt run, where AsmFix reads it, so every retarget before that pinned
  gUseNEON to 0 and no rasterizer NEON path ran. The export now comes first; raster, bmpfilters, geom, jdcolor, jidctint
  and mcbmpcache are the modules with gUseNEON (retargeted). That alone: 45-47 -> 27-30 ms a frame.
- platform/graphics/perspective_blit.c replaces Blt32Perspective for the smooth, non-repeating case (`ir-patches.txt`
  renames raster.bc's to air_orig_Blt32Perspective, which still does the rest): four pixels at a time (one f32x4 divide,
  nearest, trunc, clamp, offsets), two pixels' 2 x 2 source blocks per bilinear step in i16x8 (top/bottom exact in 16
  bits, the vertical mix in i32x4 extmul), and a pixel pair whose source pixels are all 0 gives 0 without the
  arithmetic. Against the C path (a side-by-side check over 377 million pixels): 0.1% of channels differ, by at most 8
  of 255, from stepping x, y, w by 4 dx per lane instead of one add a pixel; the stored-back stepper matches.
  Microbenchmark: 4.4-4.8 ns a pixel (1-wide SIMD 7.4); in the movie Blt32Perspective's share at 2x went from 65 to 49
  ms a frame.

| rainbow, busy ms a frame (Chromium, SwiftShader) | devicePixelRatio 1 | 2 (2160 x 2160 drawing buffer) |
| ------------------------------------------------ | ------------------ | ------------------------------ |
| before (C path)                                  | 45-47              | (not measured; ~4x the pixels) |
| NEON paths on                                    | 27-30              | 94                             |
| + perspective_blit.c                             | 28-31              | 81-95                          |

At devicePixelRatio 1 the movie now keeps its 24 fps; on a 2x screen the player draws four times the pixels (AIR's high
display resolution) and runs at 10-12 fps. Left: FillRect and BuildLinearGradientSlab (the planes' bitmaps are redrawn
every frame), Composite3dSlab, texSubImage2D.

## BGRA pictures; big blurs

**isle's level transitions** came out wrong because the WebGL layer refused ReadPixels in BGRA.

**zook's blur scenes.** Layers up to 8221x5259 at quality 3, mostly transparent. platform/graphics/box_blur.h is AIR's
box blur four rows at a time in SIMD, now skipping transparent spans; platform/graphics/bitmap_blit.c is
PixelBlit32Ato32 in SIMD. Both are byte-identical to AIR's (tests/native). About 3.0-3.5 -> 4 fps in the scene on four
cores without a graphics card; Adobe's Linux projector does about 2 there. Filters run on the CPU in both. What is left:
blur 46%, blits 18%, clearing and freeing the layers 20%; Flash can split filters over threads; so do we where the page
allows it ([engine.md](engine.md), Helper threads).

## Geometry; the "software" Stage3D

**Geometry** (platform/graphics/geometry.c). Off-stage objects in SWF 9 and hit tests of objects with no parent use
AIR's shortcuts; replaced. MatrixConcat, MatrixInvertTest, MatrixTransformPoint and MatrixDeltaTransformPoint are in C
with Adobe's x87 rounding: wide sums, the determinant and the last sum rounded to float, then twips.

**Stage3D "software"** (platform/graphics/stage3d.c) gets the WebGL context instead of #3702.

## The WebGL layer's names

**Shaders and programs** (src/gl/programs.ts) follow OpenGL's lifetimes: a deleted shader keeps its name while a program
has it attached, a deleted program while it is in use. After that the name stands for one deleted WebGL object shared by
all of its kind, so a stray call gets what it got before (WebGL refuses deleted objects, but throws for null) and the
old object and its uniform locations can go. Numbers are never given twice.

**Functions** that WebGL lacks or names otherwise do nothing, and the console says so once. That hid glClearDepthf
(WebGL: clearDepth) for long: every depth clear was to 1, whatever Context3D.clear() asked. Flash Player 32's projector
(Linux, software) clears to the depth asked for: `st3dgreater.swf`.

## Exact pixels; four Stage3Ds

Ruffle's suite (4,707 tests): 3,988 pass, 372 more differ only in float digits, order of warnings or the like (LOOSE),
310 fail, 35 need more ticks, 2 stop. 84 of the failures print exactly what Adobe's Windows projector prints over HTTP;
most others need a debug player's error texts. HTTP comparisons matter: over `file://` the projector's sandbox answers
differ.

**Pixels** (252 pictures compared with Adobe's Windows projector, all equal). Colour matrix and colour transform round
as the x86 SIMD code does (Intel's packed multiply keeps the high half without the half bit). Bitmap smoothing has four
modes by quality and SWF version. AVM1's Add2 calls valueOf in Windows' order. Object bounds depend on the SWF version
_of the object's own movie_ (> 10), not the root's. JPEG: Adobe's inverse DCT and colour conversion rounding, so
pictures match bit for bit.

**Four Stage3Ds** (platform/graphics/stage3d_list.c). AIR's loops over them are unrolled for a count of one. Entry 0
alone still draws straight into the window's framebuffer. The first context for another entry switches all of them to
textures, put in the window in order under the display list; entry 0's back buffer is configured again for that.
StageVideo is offered for every SWF version.

## Blend modes and filters in SIMD

**Effects.** Blend modes and filters have SIMD rows (platform/graphics/row_copies.c and the filter code): most bitmap
blends and filters take as long as in Adobe's Windows projector or less. Vector shapes are still about 1.5 times slower
(60 shapes: 16 ms against 10.8 ms), colour transform, glow, colour matrix and smooth rotation 1.2 to 1.4 times. Radial
gradients and convolution follow Windows' code: 79 of 80 pictures equal, the other differs in one pixel by one level.

## Blur in place; waiting for the GPU

**Blur** (`platform/graphics/box_blur_bands.c`): AIR turns the picture, blurs the rows, and turns it back, with a second
full-size buffer. Large pictures go in bands of columns instead, the same pixels. wasm memory never shrinks, so the peak
is what counts: 701 -> 626 MB in a game that blurs a 165 MB picture.

**GPU stalls**: resolving a multisampled picture asked WebGL for the renderbuffer's size (getRenderbufferParameter and
getFramebufferAttachmentParameter wait for the GPU process). gles.ts notes sizes and attachments as they are set: script
time of a small game halved (8.5 -> 4.3% of a core). The rest of the glGet calls are answered by the browser without a
round trip.

## Vector shapes; a slow game scene

**Antialiased shapes** (`platform/rasterizer/`: `active_edges.c` turns edges into runs, `paint_runs.c` runs into pixels,
`blend_steps.c` prepares blend modes): the span routines of AIR's rasteriser in SIMD, the same pixels (random vector
scenes, a checksum each, two builds compared; 9,000 scenes, none different). `BitmapData.draw` of 60 stacked shapes 16
-> 15.3 ms, in a layer 23 -> 18, multiply 24 -> 19.7, add 23.5 -> 19.7, overlay 25 -> 21.5; ordinary art (`Tiles.hx`)
9.33 -> 9.17. Adobe's projector is still faster on the stacked shapes: 10.75, 14.66, 12.75, 17, 17. Dropped: edges in
arrays from one arena; faster on stacked shapes, slower in the game below.

**The one-channel box blur** (alpha of drop shadows, glows, bevels; `platform/graphics/box_blur_alpha.c`) handles 16
rows at a time: 300x200 0.103 -> 0.027 ms, 60x60 0.004 -> 0.001. 12,000 random cases give AIR's bytes.

**A game that slows down in one place** (a Sploder platformer, its level edited so that the player starts there):

- No leak while playing: over 120 seconds of walking the wasm memory stayed the same, the JS heap at 5-7 MB and the time
  per picture level.
- The cost belongs to the place. The game redraws backdrop, tiles and filtered characters with `BitmapData.draw` each
  frame: 15-16 ms a picture beside the sign, 24-26 ms at the worst spot, of the 33 ms that 30 fps allow. A CPU slowed by
  1.25 gives 24 fps there, by 1.5 20, by 2 14.
- The collector (MMgc, incremental) runs about every 5 seconds for 0.7 seconds, 100 ms in all, up to 19 ms in one frame;
  those are the longest frames (37-41 ms, the middle one 20). That is AIR's own pacing, left alone.
- About 5 ms a picture under "(program)" in headless Chromium is its software compositor reading pixels back, which a
  machine with a GPU does not do.

**Looking for surfaces** (Sploder's platformers, with hundreds of children). Before every frame
`SObject::PrecomputeSurfaceBounds` walks the whole display list for objects with a filter, `cacheAsBitmap` or 3D, and
multiplied each one's matrices before it found out that there was nothing to do. `ir-patches.txt` leaves at once for an
object without auxiliary data, and for one whose data has no surface and no 3D viewport and that has no children.

**Replaying after a death** (the same game, and a lighter one of the same engine):

- The game froze for about a second. 638 of the 996 ms of tearing the level down was `SObject::CreateChildArrayCache`: a
  container's array of children was thrown away at every removal and built again by the next
  `numChildren`/`removeChildAt`, quadratic in the children. Now only the leaving child's entry goes
  (`platform/script/child_lists.c`, called from `DisplayList::RemoveParent`, and `SetParent` for a child that moves,
  through `ir-patches.txt`). Removing 6000 children from the end: 1001 -> 41 ms; the first 220: 5 ms. The order after
  16,000 random changes is the same. The teardown in the game: ~1000 -> 384 ms.
- What is left is the game building its level (its own scripts, XML, `BitmapData.draw`; about 1.1 + 0.9 s under the
  profiler), nothing standing out.
- Memory grows by about 13 MB at each replay of the lighter game: it loads its library SWFs with `loadBytes` again and
  keeps the old ones. Adobe's projector grows too, about 20 MB at each (104 -> 262 MB in 8 replays), so it is the game's
  doing. Embedded movies that are let go of are freed here (12 loads: 1-2 left, as many as with 5). In Wine the game
  needs its music taken out: without a sound device its replay throws.

## A slow Sploder scene again

- **The slow Sploder scene again**, before the work on shapes and blur against now, two alternating runs of 20 s each
  while walking: 23.7 -> 23.1 ms of script a picture, 29.5 -> 29.8 pictures a second. The faster routines are a small
  part of that scene; its cost is the full redraws.

## Blending in older Firefox; a movie that needs too much memory

- **White shapes where a blend mode should be, only in Firefox 128 and older.** Their optimising wasm compiler swaps the
  two sides of `v128.bitselect` when the mask is a constant made of whole lanes (fuzzed: 280 of 2,835 such forms wrong
  in 115, 122, 124 and 128, none in 140; the baseline compiler is right, so it began after a while). `withAlpha` in
  blend_modes.c, the one user, is a shuffle now: same pixels, same cost. The player's other 1,475 forms of shuffles and
  constant operands are right in 100, 115, 121 and 140. `release.sh` stops if such a bitselect comes back. To see it at
  once: `javascript.options.wasm_baselinejit=false`. Checked with the reported movie in Firefox 100, 115, 121, 128
  and 140.

- **Open**: a movie whose camera zoom needs filtered bitmaps of 320 MB each (vfxtest.swf) runs out of memory at frame
  ~244. Adobe's 32-bit Flash Player 32 does too, in the same scene. About 1 GB is needed there and 2 GB is the limit, so
  free memory in pieces is the likely reason (not confirmed). Firefox before 113 has no `DecompressionStream`: a
  compressed movie without a size of its own in the page is shown at 320x240.

## shooter.php against the projector

- **shooter.php** (sploder.net): the obstacle's flash and the X laser compared with Adobe's projector. Both flash the
  same pictures; with X held for 25 seconds the ray flickers alike and the strength drains alike. No difference found,
  nothing changed.
- Not a bug: `getStackTrace()` is null for movies below SWF 18, as in the release Flash Player. The debug projector, our
  reference, always has one, and Haxe's own library fails without it.

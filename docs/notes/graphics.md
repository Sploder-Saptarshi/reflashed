# Graphics and speed

How our pictures come to match Adobe's pixel for pixel, and what made drawing fast.

Times vary by about 20% from run to run on the machines used here. None of them has a GPU, so Chromium draws with
SwiftShader.

## How close the pixels are

252 pictures were compared with Adobe's Windows projector, and all are equal. These details matter:

- Colour matrix and colour transform round as the x86 SIMD code does. Intel's packed multiply keeps the high half
  without the half bit.
- Bitmap smoothing has four modes, chosen by quality and SWF version.
- An object's bounds depend on the SWF version _of its own movie_ (over 10 or not), not on the root's.
- JPEG uses Adobe's rounding in the inverse DCT and the colour conversion, so pictures match bit for bit.
- Radial gradients and convolution follow Windows' code. 79 of 80 pictures are equal, and the other differs in one pixel
  by one level.

Of the 4,707 movies in Ruffle's suite, 3,988 pass, 372 more only differ in things like float digits or the order of
warnings, 310 fail, 35 need more ticks and 2 stop. 84 of the failures print exactly what Adobe's Windows projector
prints over HTTP, and most others need a debug player's error texts. Compare over HTTP, because the projector's sandbox
gives other answers over `file://`.

### Geometry

Objects off the stage in SWF 9, and hit tests of objects without a parent, take shortcuts in AIR that Flash Player
doesn't. `platform/graphics/geometry.c` replaces them. MatrixConcat, MatrixInvertTest, MatrixTransformPoint and
MatrixDeltaTransformPoint are written in C with Adobe's x87 rounding: sums are wide, the determinant and the last sum
are rounded to float, and then to twips.

## Stage3D and the WebGL layer

**Software mode.** A movie that asks for Stage3D's "software" renderer gets the WebGL context instead of error #3702
(`platform/graphics/stage3d.c`).

**Four Stage3Ds** (`platform/graphics/stage3d_list.c`). AIR's loops over them are unrolled for a count of one. While
only entry 0 is in use, it draws straight into the window's framebuffer. The first context for another entry switches
all of them to textures, which are put into the window in order, under the display list. Entry 0's back buffer is
configured again for that. StageVideo is offered for every SWF version.

**Shaders and programs** (`src/gl/programs.ts`) live as long as OpenGL says. A deleted shader keeps its name while a
program has it attached, and a deleted program while it is in use. After that, the name stands for one deleted WebGL
object shared by all of its kind, so the old object and its uniform locations can go. A stray call then behaves as it
did before, because WebGL refuses deleted objects but throws for null. Numbers are never given twice.

**Functions that WebGL lacks**, or that have another name there, do nothing, and the console says so once. For a long
time that hid `glClearDepthf` (`clearDepth` in WebGL), and every depth clear was to 1 whatever `Context3D.clear()` asked
for. Flash Player 32 clears to the depth asked for (`st3dgreater.swf`).

**Reading pixels in BGRA** has to work. While the layer refused it, the level transitions of isle.swf came out wrong.

**Waiting for the GPU** is expensive, and some calls do it without looking like it:

- `glGetError` took 5.6% of a software-rendered frame. It is answered with 0 unless the page has `?glerrors`.
- Resolving a multisampled picture asked for the renderbuffer's size (`getRenderbufferParameter`,
  `getFramebufferAttachmentParameter`). `gles.ts` now notes sizes and attachments as they are set. That halved the
  script time of a small game, from 8.5% of a core to 4.3%. The browser answers the remaining glGet calls without a
  round trip.

## Making AIR's code fast

**Optimise for speed.** Apple built the bitcode for armv7 with `-Os`. `retarget.sh` removes `optsize` and `minsize` and
runs LLVM's O2 for wasm32 with SIMD128 before the GC spills. The player grows by 4%.

**Use the NEON code.** `gUseNEON` used to be fixed at 0, so none of the rasteriser's NEON paths ran. Now it is only
fixed for functions whose NEON path has assembly we can't translate, calls a routine that only exists as assembly, or
uses an intrinsic that `lowerNeon` lacks. The others run their NEON code as SIMD128 (`AIR_NEON`, on by default).
`vqdmulh` on eight 16-bit lanes becomes i32x4 multiplies and `i16x8.narrow_i32x4_s`. AsmFix reads the variable during
the first `opt` run, so it has to be exported before that.

What the first of these steps gained (medians of 3):

|                                           | `-Os`                       | O2 and NEON         |
| ----------------------------------------- | --------------------------- | ------------------- |
| 640x480 software raster, ms per frame     | 27.5 (29.4 with glGetError) | 23.9                |
| 1080x1080 with 3D bitmaps, ms per frame   | 46.9                        | 38.5-40.8           |
| JIT benchmark, with the JIT / interpreted | 1413 / 5337 ms              | 1147-1301 / 4968 ms |
| A light movie, ms per frame               | 1.04 (2.26 with glGetError) | 0.96                |

Wherever we replaced a routine of AIR's with SIMD, the bytes are the same unless it says otherwise below, and
`tests/native` checks it on random input.

**8-bit bitmaps.** A game drawn in pixel art and scaled up to a large window spends most of its painting in
`CRaster::Blt8toI`, which reads a row of an indexed bitmap. AIR's (grafted from the arm64 build) looks at the palette
pointer for every pixel. Ours (`platform/graphics/row_copies.c`) reads it once, looks up four pixels at a time, and
writes a run at once where magnification repeats one bitmap pixel. `tests/native/blit8.spec.ts` compares the two. It was
what slowed Super Mario 63 at 2560x1440: half of the profiler's samples on its title screen and a third in a level. A
frame there went from 43 ms to 29 ms on the title screen and from 45 ms to 22 ms in the level, both inside the 31 ms
that the movie's 32 frames a second allow. These time the player's own work, without the upload to the GPU.

### 3D bitmaps

"3d rainbow is so awesome 3" has four planes in 3D at 1080x1080. 68% of a frame was `CRaster::Blt32Perspective`, which
drew about 2.9 million pixels a frame at 11 ns each. The planes' cached bitmaps are 2115 pixels wide and about 70%
transparent, and Flash Player draws the same spans.

`platform/graphics/perspective_blit.c` replaces it for smooth bitmaps that don't repeat; AIR's version still does the
rest. It steps four pixels at a time and blends two at a time, and a pair whose source pixels are all 0 gives 0 without
any arithmetic. A pixel takes 4.4 to 4.8 ns. Over 377 million pixels, 0.1% of the channels differ from AIR's, by at most
8 of 255, because x, y and w advance by 4 dx per lane instead of one step per pixel.

| Busy ms per frame         | devicePixelRatio 1 | devicePixelRatio 2 |
| ------------------------- | ------------------ | ------------------ |
| C code                    | 45-47              | not measured       |
| With NEON paths           | 27-30              | 94                 |
| With `perspective_blit.c` | 28-31              | 81-95              |

At a devicePixelRatio of 1 the movie keeps its 24 fps. At 2 there are four times as many pixels, and it runs at 10 to 12
fps. What is left is FillRect and BuildLinearGradientSlab (the planes' bitmaps are redrawn in every frame),
Composite3dSlab and texSubImage2D.

### Blurs

The game zook has blurred layers of up to 8221x5259 at quality 3, mostly transparent. `platform/graphics/box_blur.h` is
AIR's box blur for four rows at a time, and skips transparent spans. `platform/graphics/bitmap_blit.c` is
PixelBlit32Ato32 in SIMD. The scene went from about 3.0-3.5 to 4 fps on four cores; Adobe's Linux projector does about 2
there. Filters run on the CPU in both. Of what remains, the blur takes 46%, blits 18%, and clearing and freeing the
layers 20%. Flash can split filters over threads, and so do we where the page allows it
([engine.md](engine.md#helper-threads)).

**The one-channel blur** for the alpha of shadows, glows and bevels (`box_blur_alpha.c`) handles 16 rows at a time.
300x200 takes 0.027 ms instead of 0.103. It gave AIR's bytes in 12,000 random cases.

**The loops of shadows, glows and bevels** (`shadow_rows.c`) turn the blurred alpha into colours. AIR's look at one
pixel at a time and ask the filter for its type at each change of value. Ours work on four pixels, and ir-patches.txt
calls them in place of all six loop nests of `DropShadowFilter::PerformFilterThread`. Knockouts have loops of their own,
and Super Mario 63's file select screen is made of them, so speeding up only the plain ones did nothing for it. With
helper threads, knockout rows are shared among them unless the source bitmap overlaps the output.
`movies/corpus/src/filt_shadow_exact.hx` compares a few hundred random filters with checksums of what AIR's own loops
gave. With `count=6000` it agreed with them on one thread and with helpers.

Most of a knockout bevel changes nothing. On File select, 37% of its groups of four pixels land where the output is
already empty, and in 46% of blocks of sixteen both samples see the same flat alpha, so their colour is none. Both are
stepped over. A partly transparent output pixel is not: AIR unpremultiplies and premultiplies it again, which we leave
to the one-pixel path rather than assume it gives the pixel back.

Where the weights add up to 257 or less, as they do, eight pixels are sampled at once in 16 bits. A colour matrix reuses
the last four results where four pixels repeat, as flat areas do. Dividing the blur's sums with 16-bit multiplies
instead of 32-bit ones was tried and measured no faster.

**Bitmaps drawn pixel for pixel** (`CompositeFastBitmapSlab`, in `row_copies.c`) are composited four pixels at a time.
`movies/corpus/src/bmp_fill_exact.hx` checks them against AIR's loop.

Super Mario 63 at 2560x1440, median frame of the player's own work (no upload to the GPU), on a 4-core virtual machine;
32 frames a second allow 31 ms. A figure moves by a few milliseconds from run to run.

| Screen           | Before   | One thread | Helper threads |
| ---------------- | -------- | ---------- | -------------- |
| File select      | 44-54 ms | 31-34 ms   | 24-29 ms       |
| Opening cutscene | 17-20 ms | 15 ms      | 9 ms           |

File select's cost lasts as long as the screen is up. With helper threads it is within the 31 ms of a frame at 32 fps;
on one thread it is at or just over it. Not measured on a real GPU: here the software GPU draws such a screen at 11 fps
by itself, and sending the picture takes about 2 ms more of the page's thread.

When measuring with the GPU's calls stubbed out, keep something on the page repainting: headless Chromium otherwise
drops to 15 frames a second.

Compiling with `-O3` gained nothing, neither our graphics code nor AIR's raster, text and filter modules.

Not done: caching filter results. 37% of File select's passes of the one-channel box blur repeat an earlier input, but
every movie whose pictures do not repeat would pay for the comparison.

The one-channel box blur, which bevels and glows use, looks for runs of 16 flat columns, whose output repeats: flat
shapes blur 20% faster and the worst case (noise) about 2% slower. The colour blur does not look: noisy colour pictures
got 6% slower from it.

**Memory.** AIR turns a picture, blurs the rows and turns it back, which takes a second buffer of full size. Large
pictures are now done in bands of columns (`box_blur_bands.c`), with the same pixels. WebAssembly memory never shrinks,
so the peak is what counts: 626 MB instead of 701 in a game that blurs a 165 MB picture.

### Blend modes and filters

Blend modes and filters have SIMD rows (`platform/graphics/row_copies.c` and the filter code). Most of them take as long
as in Adobe's Windows projector, or less. Colour transform, glow, colour matrix and smooth rotation take 1.2 to 1.4
times as long.

### Vector shapes

`platform/rasterizer/` has the span routines of AIR's rasteriser in SIMD. `active_edges.c` turns edges into runs,
`paint_runs.c` turns runs into pixels, and `blend_steps.c` prepares blend modes. The pixels were compared with 9,000
random vector scenes, and none differed.

| `BitmapData.draw` of 60 stacked shapes, ms | Before | Now  | Adobe's projector |
| ------------------------------------------ | ------ | ---- | ----------------- |
| Plain                                      | 16     | 15.3 | 10.75             |
| In a layer                                 | 23     | 18   | 14.66             |
| Multiply                                   | 24     | 19.7 | 12.75             |
| Add                                        | 23.5   | 19.7 | 17                |
| Overlay                                    | 25     | 21.5 | 17                |

Ordinary art (`rastertiles`) went from 9.33 to 9.17 ms. We also tried keeping edges in arrays from one arena. It was
faster on stacked shapes but slower in a real game, so we dropped it.

## Parts of the stage drawn again

AIR redraws a changed part in a surface only as wide as the part, addressed with the stage's x and y.
`CRaster::GetBackground32` stops at the pixel address where a surface of the stage's height would end, which such rows
pass near the bottom. Soft edges there were then blended with whatever was in memory: black, white or coloured specks on
the buttons of video players. Flash Player shows none. `row_copies.c` now asks only whether the row is one of the
surface's.

## Sploder's platformers

These games redraw the backdrop, tiles and filtered characters with `BitmapData.draw` in every frame, and have hundreds
of children on the stage. We looked at them several times.

**A game that slows down in one place.** Nothing leaks: over 120 seconds of walking, memory and the time per frame
stayed level. The cost belongs to the place. A frame takes 15 to 16 ms beside the sign and 24 to 26 ms at the worst
spot, out of the 33 that 30 fps allow. A CPU that is 1.25 times slower gives 24 fps there, 1.5 times 20, and 2 times 14.
The collector runs about every 5 seconds for 0.7 seconds and takes up to 19 ms in one frame, which makes the longest
frames (37 to 41 ms). That is AIR's own pacing. In headless Chromium, about 5 ms a frame under "(program)" is its
software compositor reading pixels back, which doesn't happen with a GPU. The faster shapes and blurs above only save a
small part here (23.7 to 23.1 ms of script a frame), because the time goes into the complete redraws.

**Looking for surfaces.** Before every frame, `SObject::PrecomputeSurfaceBounds` walks the display list for objects with
a filter, `cacheAsBitmap` or 3D. It multiplied each object's matrices before finding out that there was nothing to do.
`ir-patches.txt` now returns at once for an object without auxiliary data, and for one without children whose data has
neither a surface nor a 3D viewport.

**Freezing for a second after a death.** Of the 996 ms it took to tear a level down, 638 were in
`SObject::CreateChildArrayCache`. A container's array of children was thrown away at every removal and built again by
the next `numChildren` or `removeChildAt`, which is quadratic in the number of children. Now only the entry of the child
that leaves is removed (`platform/script/child_lists.c`, called from `DisplayList::RemoveParent`, and `SetParent` for a
child that moves). Removing 6000 children from the end takes 41 ms instead of 1001, and the game's teardown 384 ms. The
order after 16,000 random changes is the same. What is left is the game building its level.

**Memory grows by about 13 MB with every replay** of the lighter game. It loads its library SWFs with `loadBytes` again
and keeps the old ones. In Adobe's projector it grows too, by about 20 MB each time, so this is the game's doing.
Embedded movies that are let go of are freed here: after 12 loads 1 or 2 are left, as many as after 5. If you test this
in Wine, take the game's music out, because without a sound device its replay throws.

**shooter.php** was reported for the obstacle's flash and the X laser. Compared with Adobe's projector, both flash the
same pictures, and with X held for 25 seconds the ray flickers and the strength drains alike. There was nothing to fix.

## White shapes in Firefox 128 and older

The optimising compiler of these versions swaps the two sides of `v128.bitselect` when the mask is a constant made of
whole lanes. Of 2,835 such forms, 280 were wrong in Firefox 115, 122, 124 and 128, and none in 140. The baseline
compiler gets them right, so a movie looked fine at first and then showed white shapes where a blend mode should be.

Only the function in `blend_modes.c` that copies alpha into the colour channels (now `with_alphas`) used one. It is a
shuffle now, with the same pixels at the same cost. The player's other 1,475 forms of shuffles and constant operands are
right in 100, 115, 121 and 140. `release.sh` stops the build if such a bitselect comes back. To see the fault at once,
set `javascript.options.wasm_baselinejit` to `false`.

## Known problems

- vfxtest.swf runs out of memory around frame 244, when its camera zoom needs filtered bitmaps of 320 MB each. Adobe's
  32-bit Flash Player 32 does too, in the same scene. The scene needs about 1 GB and the limit is 2 GB, so the likely
  reason is that free memory is in pieces, but we haven't confirmed it.
- Firefox before 113 has no `DecompressionStream`, so a compressed movie to which the page gives no size is shown at
  320x240.
- `getStackTrace()` is null for movies below SWF 18. That is how the release Flash Player behaves, so it isn't a bug,
  though the debug projector always has a stack trace and Haxe's own library fails without one.

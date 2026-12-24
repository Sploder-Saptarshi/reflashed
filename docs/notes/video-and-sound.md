# Video, sound, camera and microphone

Codecs, clocks, hardware decoding, publishing.

## A sound clock that froze

- **Dance animation freezes until Play is toggled.** The sound clock: src/player/host/ uses the page clock while the
  AudioContext is suspended (Chrome: until the first click) and the AudioContext clock once it runs. Stream sound queued
  on the page clock (seconds since the page opened) then counted as seconds "ahead" on the AudioContext's clock (seconds
  since it started), so the player stopped feeding sound and the stream-synced timeline stood still for as long as the
  page had been open before the click. Toggling Play rebuilt the streams. Fix: when the clock source changes, every
  stream's end time moves to the new clock's now. Reproduced with dojo.swf (suspended context resumed at 10 s: one 10.6
  s gap before, none after).

## Video

Before this session no video played. References: Adobe's 32.0.0.465 projectors (Linux on Xvfb, Windows under Wine) for
pixels, events and sound, and Flash Player 35's arm64 code where a number had to be known.

**What was already there.** AIR's iOS library has the whole of NetStream (FLV and MP4 parsers, buffering, events), the
Sorenson, VP6 and Screen Video decoders, and ADPCM, PCM, Nelly, Speex and G.711. It leaves H.264 and AAC to the phone.
Those two and MP3 are FFmpeg n7.1.1 (`codecs/`, built by `ffmpeg.sh`, LGPL 2.1 configuration), put behind AIR's own
decoder classes. `codecs/ffmpeg.patch` gives them the deviations of Flash's decoders. VP6 on armv7 is assembly; `all.sh`
takes the C routines from the arm64 slice (module 1134).

**Threads.** AIR decodes on threads of its own. We have one, so four modules (filestream, NetStream, AsyncAVDecoder,
VP6Codec) are compiled with their thread functions as coroutines (ThreadCoro), which
platform/threads/background_threads.c resumes.

AsyncAVDecoder decodes one picture ahead and then sleeps, for up to a second, until a picture that was shown is
released. The first picture stays on the screen until the second is there, so nothing was released, and an H.264 stream
without B-frames stood still for its first second and then skipped to where the sound was. Our `decode_thread.c` wakes
the thread when a picture is taken as well.

**Picture, identical to the projector's for the clips compared:**

- Quality: the desktop starts at "high" (4x4 samples), AIR iOS at medium; patched.
- YUV to RGB: `(l + 2*coef*(chroma-128)) >> 7`. 709: `l=(Y-16)*149`, R +230V, G -28U -68V, B +270U; 601: 204, -50, -104,
  258; FCC: 204, -48, -104, 260; SMPTE 240M: 230, -34, -70, 266. Full range luma: 129/128. The table based version is
  only used for the last column of embedded video. H.264's matrix comes from the SPS (5, 6: 601; 4: FCC; 7: 240M; all
  else, and none given: 709).
- H.264 deblocking: Flash's decoder (MainConcept) leaves the standard inside partitioned inter macroblocks, for intra
  macroblocks in P and B slices, and for streams that may hold fields; see the comments in ffmpeg.patch. 10 bit chroma
  is kept to 9 bits. PTS is the tag's time plus the signed 24 bit offset, held to +-8000 ms.
- H.263 deblocking (platform/media/h263_deblocking.c), scaled software video (platform/media/video_blit.c, with the
  desktop SIMD code's signed 16 bit fraction), Video.smoothing and smoothed bitmaps (platform/media/video_smoothing.c,
  for AS3 and AS2, platform/graphics/smooth_bitmap.c).

**StageVideo** (platform/media/stage_video.c). In a window the desktop player has no GPU planes: it composites up to
eight in software (CPUVideoPlane), also for old SWF versions. AIR iOS has one GPU plane. Its View was compiled with a
ColorConverter_t 16 bytes longer than the converter's own, so it compared the wrong fields (`ir-patches.txt`, View). Two
planes match the projector to the pixel. On the desktop GPU planes appear only in fullscreen; we stay in software there.

**Sound** (`tests/player/sound-formats.spec.ts` plays AAC and MP3 of several rates and channels):

- The AudioQueue (apple/AudioToolbox/AudioQueue.m) calls back when a buffer has been heard, not when it was handed over:
  8 buffers (186 ms) in flight, opened with one full and seven 32-frame silent ones. NetStream.time follows from this.
- AAC: the first frame is silent but counts; more than two channels are folded down by position in the stream, whatever
  layout is declared. What still differs is AAC's noise substitution and Nelly's noise fill, random in both players.
- MP3 (codecs/mp3.c): Flash's framing rules (8 KB window, `CMpegBitStream::DoSync`): the first sync needs two matching
  headers a frame apart, a frame whose bit reservoir is missing is silent as a whole, the last frame is played. Seeking
  matches the Windows projector (within 2 of 32768); the Linux projector differs from both.
- Resampling (platform/media/sound_resampling.c): 32-tap Kaiser windowed sinc; iOS has an empty filter there.
  CSoundDecomp has 4-aligned doubles (armv7 iOS), as every C mirror of an AIR object must.

**NetStream.** 100 ms default buffer and 30 s behind the playhead, as on the desktop (iOS: 3 s). Event order and API
results match (videoapi.hx, videoev.hx, AS2: videoev-as2.as) up to timing: the order of Play.Start and Buffer.Full at
the start and `time` within 0.1-0.3 s vary on the projector from run to run too. The projector must have a sound device
for this (a PulseAudio null sink will do): without one `audioCodec` is 128 and it sends extra Buffer.Full events.

**Known differences.** Fullscreen StageVideo has not been compared. The Linux projector ignores a StageVideo's zoom
while paused; ours changes it, as on Windows. Video to a Stage3D VideoTexture draws, but the projectors here refuse it
on their software driver (#3684), so its colours are unchecked. Still missing: camera, microphone, RTMP (sockets), DRM.

## H.264 in hardware; drawing video

**Hardware decoding** (codecs/h264.c `get_browser_frame`, src/player/host/ `host_vdec_*`). Where the browser decodes
H.264 on the GPU (WebCodecs, `hardwareAcceleration: 'prefer-hardware'`), the stream goes there, as with Flash Player's
"Enable hardware acceleration" (on by default) and while `NetStream.useHardwareDecoder` is true. FFmpeg does the rest:

- 8 bit 4:2:0 progressive streams only (`ff_h264_stream_info`, ffmpeg.patch): Flash shows the others in its own way.
- AIR's decode thread fits an asynchronous decoder: ConsumeData may answer false ("not now", it keeps the payload and
  asks again in 5 ms), GetFrame may have nothing, and a finished picture ends the thread's sleep
  (`reflashed_coro_wake`). EOF can come while a payload is still refused, so the end is only sent after it (`held`,
  `endWanted`).
- Pictures are copied out (I420 or NV12) as they arrive, since a decoder has few. The colours stay Flash's: the matrix
  and range come from the SPS, not from the browser.
- When the browser fails, at any point (unsupported, an error, no pictures for 2 s, a stream that doesn't start with a
  key frame), FFmpeg replays what was kept since the last key frame and drops what was shown already. Injected failures
  at packets 1, 7, 60 and 200 lose no picture.
- The pictures are the standard's. Adobe's software decoder deviates a little from it, and FFmpeg here copies that, so
  the two paths differ: by up to 10 levels in some 5% of the samples of a normal 360p clip, more in extreme streams (the
  same as native FFmpeg with and without ffmpeg.patch).
- Firefox 140 (Linux) gives only RGB pictures, converted with its own colours: it stays with FFmpeg (`noPlanes`).
- StageVideo's renderState still says "software".

The machines here have no GPU, so real hardware is untested; `?hwvideo=any` (also `hwVideo: 'any'` in the config) takes
the browser's software decoder and runs the same code, `?hwvideo=0` never uses it.

**Drawing.** The YUV to RGB conversion (platform/graphics/yuv_to_rgb.c) and AIR's MipMapHelper (32 bit) are SIMD now:
the first about 3.5 times faster, both byte-identical to the old loops on random data and in 164 clips.

Page thread busy, 30 fps clips shown at 550 x 309, 4 cores without a GPU:

| clip  | before                  | FFmpeg   | browser's decoder |
| ----- | ----------------------- | -------- | ----------------- |
| 720p  | 62%                     | 54%      | 32%               |
| 1080p | 100%, 325 of 358 frames | 99%, 357 | 38%, 358          |

## Camera and microphone

`platform/media/capture.h` (player side) and `src/player/capture/` (getUserMedia). AIR has Flash Player's own Camera,
Microphone, codecs and publishing; what was missing is the privacy part, which AIR leaves empty, and the devices.

- `SettingsManager::IsMuted(object, ask)` asks the host. Two questions: Flash Player's (the settings movie's Mode 2,
  `requestPrivacy` in src/settings/, answered 1 or 0), then the browser's, once, for all the kinds asked for meanwhile.
  Movies ask in every frame, so a question that could not be shown (a player under 215 x 138) counts as refused until
  the panel is used.
- `DoPrivacyStatus` sends `Camera.Muted`, `Microphone.Unmuted`, ... to the AS3 object or to `onStatus`. AS3 listeners
  are found by the _interned_ type string: `PlayerAvmCore::constant(109)` is "status"; a new string with the same text
  finds nobody.
- PlatformCamera's modes, start, stop and frames are replaced. Any size works: the page covers the wanted size and
  crops. Frames are BGRA, the bottom row first. A picture is pulled when the browser has a new one
  (requestVideoFrameCallback).
- The microphone is an Audio Queue input (apple/AudioToolbox/AudioQueue.m). `Microphone::ThreadBody` is a coroutine:
  `ir-patches.txt` puts a DoSleep(0) before each provider read, since the provider itself sleeps too deep for one. An
  AudioWorklet from a blob records; ScriptProcessor where the page's CSP forbids blob scripts.
- `getEnhancedMicrophone()` takes the sound from the other Microphone objects, which hear `Microphone.Unavailable`:
  documented behaviour.
- Published to an RTMP server through scripts/socket-proxy.ts and read back with ffmpeg: Sorenson H.263, Nellymoser and
  Speex are right. `H264VideoStreamSettings`: see below.
- A C declaration with another return type links with a warning and _traps when called_. There were three (SetVariable,
  SetStage3DPlane, SBitmapCore::PICreate); player.sh fails on them now.

## Publishing H.264

**H.264 publishing** (`platform/media/h264_publishing.c`, `host_venc_*` in src/player/host/). AIR's phones have
`NetStream.videoStreamSettings` without code behind it.

- The settings live in `GC::AllocRCRoot` memory, one per NetStream, dropped by its destructor. An RCObject held from a
  plain GCRoot would be freed by the reference counter.
- `SorensonVideoCompressor::CreateVideoMessage` is asked for a message per picture. With H.264 settings on its NetStream
  the picture goes to WebCodecs' `VideoEncoder`, and what the encoder has finished comes back: the AVC sequence header
  first, then pictures, each with the time it was taken. `HaveMessage` (false in AIR) makes the camera ask until the
  queue is empty, so a message is usually one picture late.
- Profile and level are the movie's; a level too low for the picture is raised, an encoder that refuses is tried with
  3.1 and 5.1. Odd sizes lose a row or column. Bandwidth 0 means "whatever the quality takes": 0.12 bits a pixel at
  quality 80, doubling every 20.
- Without an encoder Sorenson goes out as before.
- Read back from an RTMP server with ffmpeg: baseline and main are right, 15 pictures a second, a key frame every 15.

## Garbled VP6; sound that stops

- **Garbled VP6 video** (Newgrounds 500616). `Copy12x12_C` came from the arm64 slice, whose rows are 16 bytes apart; the
  armv7 predictor and loop filter around it use 12, so blocks with fractional motion across an old block edge were
  sheared. It is now in `platform/media/codec_routines.c`. `tests/native/vp6.spec.ts` compares the decoder alone with
  FFmpeg: that movie's 119 frames, and 73 with their masks, are identical.
- **Sound in a hidden tab.** The movie, and so its sound, was driven by animation frames, which a hidden tab does not
  get: 3.3 of 8 s were lost. After 60 ms without one, the sound's own `onended` events run the timers and the sound, and
  after 100 ms a whole frame (about 10 a second); a 500 ms interval does it for silent movies.
- **Sound that the browser blocks.** The context stayed suspended when it was made after the page loaded and the click
  came later (Sploder's own "Click to play"). Now any press, key or return to the page resumes it, and it is tried again
  every 250 ms once the page has had a gesture (also in another frame). Until then the page's clock stands in for the
  context's, so the sound goes on unheard and the movie does not wait. The same if a "running" context's clock stands
  still for 500 ms.
- `tests/player/sound.spec.ts` tests this in Chromium and in a real Firefox (which needs a sound device; a PulseAudio
  null sink will do).

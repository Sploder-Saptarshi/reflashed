# Video, sound, camera and microphone

AIR's iOS library has all of NetStream (the FLV and MP4 parsers, buffering, events), the Sorenson, VP6 and Screen Video
decoders, and ADPCM, PCM, Nellymoser, Speex and G.711. It leaves H.264 and AAC to the phone.

Those two and MP3 come from FFmpeg n7.1.1 (`codecs/`, built by `ffmpeg.sh` in its LGPL 2.1 configuration), behind AIR's
own decoder classes. `codecs/ffmpeg.patch` reproduces the places where Flash's decoders depart from the standard.

Pixels, events and sound were compared with Adobe's 32.0.0.465 projectors, for Linux on Xvfb and for Windows under Wine.
Where an exact number was needed, it came from Flash Player 35's code.

## Decoding on one thread

AIR decodes on threads of its own, and we have only one. Four modules (filestream, NetStream, AsyncAVDecoder, VP6Codec)
are therefore compiled with their thread functions as coroutines (ThreadCoro), which
`platform/threads/background_threads.c` resumes.

AsyncAVDecoder decodes one picture ahead and then sleeps for up to a second, until a picture that was shown is released.
The first picture stays on the screen until the second is there, so nothing was released. An H.264 stream without
B-frames stood still for its first second and then jumped to where the sound was. Our `decode_thread.c` also wakes the
thread when a picture is taken.

## Pixels

These are identical to the projector's in the clips we compared:

- **Quality.** The desktop starts at "high" (4x4 samples), AIR for iOS at medium. This is patched.
- **YUV to RGB** is `(l + 2*coef*(chroma-128)) >> 7`, where `l` is the scaled luma, `(Y-16)*149`. For full-range luma
  the factor is 129 instead of 128. AIR's version with a table is only used for the last column of embedded video.
- **H.264's matrix** comes from the SPS: 5 and 6 mean 601, 4 means FCC, 7 means SMPTE 240M, and anything else or nothing
  means 709. With the 2 multiplied in:

  | Matrix     | V to red | U to green | V to green | U to blue |
  | ---------- | -------- | ---------- | ---------- | --------- |
  | 709        | 230      | -28        | -68        | 270       |
  | 601        | 204      | -50        | -104       | 258       |
  | FCC        | 204      | -48        | -104       | 260       |
  | SMPTE 240M | 230      | -34        | -70        | 266       |

- **H.264 deblocking.** Flash's decoder (MainConcept) departs from the standard inside partitioned inter macroblocks,
  for intra macroblocks in P and B slices, and for streams that may hold fields. The comments in `ffmpeg.patch` have the
  details. Chroma of 10 bits is kept to 9. The PTS is the tag's time plus the signed 24-bit offset, held to ±8000 ms.
- **H.263 deblocking** is in `platform/media/h263_deblocking.c`. Scaled software video is in `video_blit.c`, with the
  signed 16-bit fraction of the desktop's SIMD code. `Video.smoothing` is in `video_smoothing.c`, and smoothed bitmaps
  in `platform/graphics/smooth_bitmap.c`.
- **High bit depths.** We relabelled the SPS of an 8-bit clip to see what Flash does with formats it doesn't really
  support. In High 10, 9 and 10 bits play. Profile 244 shows nothing at any depth, even for 8 bits 4:2:0, and now ours
  doesn't either. 12 bits in High 10, which the standard doesn't have, is solid green in Flash and black here.

**VP6** is assembly on armv7, so `all.sh` takes the C routines from the arm64 slice (module 1134). One of them,
`Copy12x12_C`, garbled the video of Newgrounds 500616. The arm64 version expects rows 16 bytes apart, but the armv7
predictor and loop filter around it use 12, so blocks with fractional motion across an old block edge were sheared. It
is now written in C (`platform/media/codec_routines.c`). `tests/native/vp6.spec.ts` compares the decoder with FFmpeg:
that movie's 119 frames, and 73 with their masks, are identical.

## StageVideo

In a window the desktop player has no video planes on the GPU. It draws up to eight in software (CPUVideoPlane), also
for old SWF versions, while AIR for iOS has a single GPU plane. `platform/media/stage_video.c` follows the desktop, and
two planes match the projector to the pixel. On the desktop GPU planes appear only in full screen; we stay in software
there, and `renderState` says "software".

AIR's View module was compiled with a `ColorConverter_t` 16 bytes longer than the converter's own, so it compared the
wrong fields. `ir-patches.txt` corrects that.

Some things are unchecked or different:

- StageVideo in full screen has not been compared with Adobe's.
- The Linux projector ignores a StageVideo's zoom while paused. Ours changes it, as on Windows.
- Video on a Stage3D VideoTexture draws, but the projectors here refuse it with their software driver (#3684), so its
  colours are unchecked.

## NetStream

The buffer is 100 ms by default and keeps 30 s behind the playhead, as on the desktop (iOS: 3 s).

The order of events and the results of the API match Adobe's, apart from timing (`videoapi.hx`, `videoev.hx`,
`videoev-as2.as`). The order of Play.Start and Buffer.Full at the start, and `time` within 0.1 to 0.3 s, vary from run
to run in the projector as well.

To compare, the projector needs a sound device; a PulseAudio null sink will do. Without one, `audioCodec` is 128 and it
sends extra Buffer.Full events.

## Hardware decoding

If the browser can decode H.264 on the GPU (WebCodecs with `hardwareAcceleration: 'prefer-hardware'`), the stream goes
there (`get_browser_frame` in `codecs/h264.c`, `host_vdec_*` in `src/player/host/`). This corresponds to Flash Player's
"Enable hardware acceleration", which is on by default, and applies while `NetStream.useHardwareDecoder` is true. FFmpeg
does the rest.

- Only progressive 8-bit 4:2:0 streams go to the browser (`ff_h264_stream_info` in `ffmpeg.patch`). Flash shows the
  others in a way of its own.
- AIR's decode thread suits an asynchronous decoder. `ConsumeData` may answer false for "not now", and is asked again
  with the same payload after 5 ms. `GetFrame` may have nothing. A finished picture ends the thread's sleep
  (`reflashed_coro_wake`). The end of the stream can arrive while a payload is still being refused, so it is only passed
  on after that (`held`, `endWanted`).
- Pictures are copied out as they arrive (I420 or NV12), because a decoder only has a few. The colours stay Flash's: the
  matrix and range come from the SPS, not from the browser.
- The browser may fail at any point: the format is unsupported, there is an error, no picture comes for 2 s, or the
  stream doesn't start with a key frame. Then FFmpeg replays what was kept since the last key frame and drops what has
  been shown. We injected failures at packets 1, 7, 60 and 200, and no picture was lost.
- The browser's pictures follow the standard. Adobe's software decoder deviates from it a little, and so does our
  FFmpeg, so the two paths differ. In a normal 360p clip it is up to 10 levels in some 5% of the samples, and more in
  extreme streams.
- Firefox 140 on Linux only returns RGB pictures, converted with its own colours, so FFmpeg is used there.

We have no machine with a GPU, so real hardware is untested. `?hwvideo=any`, or `hwVideo: 'any'` in the config, runs the
same code with the browser's software decoder. `?hwvideo=0` never uses the browser's.

The conversion from YUV to RGB (`platform/graphics/yuv_to_rgb.c`) and AIR's MipMapHelper (32 bit) use SIMD. The first is
about 3.5 times faster than before, and both give the same bytes as the old loops, on random data and in 164 clips.

How busy the page's thread is with clips of 30 fps shown at 550 x 309, on 4 cores without a GPU:

| Clip  | Before                  | FFmpeg          | Browser's decoder |
| ----- | ----------------------- | --------------- | ----------------- |
| 720p  | 62%                     | 54%             | 32%               |
| 1080p | 100%, 325 of 358 frames | 99%, 357 frames | 38%, 358 frames   |

## Sound

- **The AudioQueue** (`apple/AudioToolbox/AudioQueue.m`) calls back when a buffer has been heard, not when it was handed
  over. There are 8 buffers (186 ms) in flight. `NetStream.time` follows from this.
- **Crackling.** On a device the mixer runs on Core Audio's thread, beside the main one. Here one thread does both, and
  Club Penguin crackled, mostly while it loaded and in its Dance Contest. There were two causes:
  - A queue opens with one full buffer and seven silent ones of 32 frames, only 28 ms together. Nearly every sound began
    with a gap of up to 143 ms. The seven now come back at once, to be filled.
  - A picture that takes longer to paint than there is sound ahead left a gap too. So `sound_meanwhile.c` looks at the
    queue every 64 sub-scanlines while the stage is painted, and refills it when it has less than 120 ms. No script runs
    then, so no script can see its sounds move on. `BitmapData.draw` paints in the middle of a script and is left out.

  Neither is done while AIR has threads of its own (coroutines, not the helpers), for a stream's sound comes from its
  decoder's. Refilling during a long task works because Chrome's `AudioContext.currentTime` goes on in it, and a source
  started there is heard on time. If a browser stops the clock during a task, nothing is refilled there, as before. A
  script that takes longer than 186 ms still makes a gap.

- **AAC.** The first frame is silent but counts. More than two channels are mixed down by their position in the stream,
  whatever layout is declared. AAC's noise substitution and Nellymoser's noise fill still differ, but they are random in
  both players.
- **MP3** (`codecs/mp3.c`) uses Flash's framing rules (`CMpegBitStream::DoSync` with an 8 KB window). The first sync
  needs two matching headers a frame apart, a frame whose bit reservoir is missing is silent as a whole, and the last
  frame is played. Seeking matches the Windows projector within 2 of 32768. The Linux projector differs from both.
- **Resampling** (`platform/media/sound_resampling.c`) is a 32-tap sinc with a Kaiser window. iOS has an empty filter
  there. CSoundDecomp has doubles aligned to 4 bytes, as on armv7 iOS; every C struct that mirrors an AIR object has to
  respect that.

`tests/player/sound-formats.spec.ts` plays AAC and MP3 at several rates and channel counts.

### Two clocks

Browsers suspend an AudioContext until the first click. Until it runs, the page's clock stands in for the context's, so
that the sound goes on unheard and the movie doesn't wait. The same happens if the clock of a "running" context stands
still for 500 ms.

When the clock source changes, every stream's end time has to move to the new clock's now. Before we did that, sound
queued on the page's clock counted as far ahead of the context's. The player stopped feeding sound, and the timeline
synced to it froze for as long as the page had been open before the click. Pressing Play again rebuilt the streams,
which hid the cause.

A context that was made after the page loaded, with the click coming later (Sploder's own "Click to play"), used to stay
suspended. Any press, key or return to the page now resumes it. Once the page has had a gesture, also one in another
frame, it is tried again every 250 ms.

### Hidden tabs

A hidden tab gets no animation frames, and those drove the movie and its sound: 3.3 of 8 seconds went missing. After 60
ms without a frame, the sound's own `onended` events now run the timers and the sound, and after 100 ms a whole frame,
about 10 a second. For silent movies an interval of 500 ms did it.

That interval was not enough: a browser lets a hidden page's timers run once a second, and Chrome once a minute after 5
minutes. A silent movie then stood nearly still while its `setInterval` calls went on, and on kamtape.com the rows of
thumbnails that one added piled up, unanimated, until the page crawled. So while the page is hidden, a worker's timer,
which is not slowed, drives the frames too. A page whose policy forbids blob workers keeps the slow interval.

`tests/player/hidden.spec.ts` checks the silent case, and `tests/player/sound.spec.ts` the sound in Chromium and in a
real Firefox, which needs a sound device (a null sink will do).

## Camera and microphone

AIR has Flash Player's Camera, Microphone, codecs and publishing. The devices and the privacy questions were missing.
`platform/media/capture.h` is the player's side, and `src/player/capture/` the page's, using getUserMedia.

- `SettingsManager::IsMuted(object, ask)` asks the host. There are two questions: Flash Player's own (the settings
  movie's Mode 2, `requestPrivacy` in `src/settings/`), and then the browser's, once for all the kinds asked for in the
  meantime. Movies ask in every frame, so if a question couldn't be shown because the player is smaller than 215 x 138,
  that counts as a refusal until the visitor uses the panel.
- `DoPrivacyStatus` sends `Camera.Muted`, `Microphone.Unmuted` and so on to the AS3 object or to `onStatus`. AS3
  listeners are found by the _interned_ type string. `PlayerAvmCore::constant(109)` is "status"; a new string with the
  same text finds nobody.
- PlatformCamera's modes, start, stop and frames are replaced. Any size works, because the page covers the wanted size
  and crops. Frames are BGRA with the bottom row first. A picture is pulled when the browser has a new one
  (`requestVideoFrameCallback`).
- The microphone is an Audio Queue input. `Microphone::ThreadBody` is a coroutine. The provider it reads from sleeps too
  deep in the stack for one, so `ir-patches.txt` puts a `DoSleep(0)` before each read. An AudioWorklet made from a blob
  records; where the page's CSP forbids blob scripts, ScriptProcessor does.
- `getEnhancedMicrophone()` takes the sound away from the other Microphone objects, which get `Microphone.Unavailable`.
  Adobe documents it that way.

We published to an RTMP server through `scripts/socket-proxy.ts` and read the result back with ffmpeg. Sorenson H.263,
Nellymoser and Speex are right.

A lesson from this work: a C declaration with the wrong return type links with only a warning and then _traps when
called_. There were three (SetVariable, SetStage3DPlane, `SBitmapCore::PICreate`). `player.sh` now fails on them.

## Publishing H.264

AIR's phones have `NetStream.videoStreamSettings` with no code behind it. `platform/media/h264_publishing.c` and
`host_venc_*` in `src/player/host/` provide it, using WebCodecs' `VideoEncoder`. Without an encoder Sorenson goes out,
as before.

- The settings live in `GC::AllocRCRoot` memory, one per NetStream, and its destructor drops them. An RCObject that is
  only held by a plain GCRoot would be freed by the reference counter.
- `SorensonVideoCompressor::CreateVideoMessage` is asked for a message for each picture. With H.264 settings, the
  picture goes to the encoder, and what the encoder has finished comes back: first the AVC sequence header, then
  pictures, each with the time it was taken. `HaveMessage`, which is false in AIR, makes the camera ask until the queue
  is empty. A message is usually one picture late.
- Profile and level are the movie's. A level too low for the picture size is raised, and an encoder that refuses is
  tried with 3.1 and 5.1. Odd sizes lose a row or column. A bandwidth of 0 means "whatever the quality takes", which is
  0.12 bits a pixel at quality 80, doubling every 20.
- Read back with ffmpeg, baseline and main are right, with 15 pictures a second and a key frame every 15.

# Status

Target: Adobe Flash Player 32 (libflashplayer.so, i386 Linux NPAPI), statically lifted x86 -> C -> wasm32 (~30.6k functions, ~97 MB wasm).
See docs/NOTES.md (lab notebook) and docs/HOWTO.md (commands).

Working
- Plugin loads in wasm under a Node NPAPI host and in headless Chromium (web/), plays SWFs and presents frames.
- Differential tests vs the original player running natively (tools/difftest.sh, 0 differing pixels): shapes, animation, AS2, AS3 (haxe),
  AS3 try/throw/catch (real setjmp/longjmp via wasm EH), bitmap fill, text.
- Clean lifts reproduce the working set (tools/extra_entries.txt persists on-demand and bulk-lifted functions).
- Browser host: canvas rendering, mouse/keyboard via XEvents (click.swf verified).

Known limits
- AS3 JIT must stay off (virtual mms.cfg AS3JIT=0); NanoJIT output cannot be lifted ahead of time.
- Indirect call targets that were never lifted trap with `call_ind_miss`; fix with `tools/iter.sh` (SWF=... ) which lifts and rebuilds.
  Content not covered by the tests may hit more misses.
- Keyboard input is only wired (not verified with a test). wmode=window path is less tested than opaque. Sound, video, networking and
  NPAPI scripting are not exercised. No performance or size work done (97 MB wasm, registers as globals).

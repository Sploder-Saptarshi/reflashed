# ActionScript 1 and 2

How AVM1 was lifted out of Flash Player 35.

## What AIR lacks

AIR for iOS has ActionScript 1 and 2's objects (ScriptObject, ScriptThread, ActionContext), many helpers and 100 of the
native functions. It lacks the interpreter (`CorePlayer::HandleDoActions` only clears the queue), 131 of 231 natives
(BitmapData, Sound, MovieClip, drawing, filters) and the script that defines the globals.

Flash Player 35's Debugger build for the Mac has all of these, with symbols (84,266 functions) and unoptimised:
arguments are spilled to the stack and getters are real calls, which makes its code readable for a program. `fp35lift`
turns the missing functions, and those they call that AIR lacks, back into LLVM IR.

## Matching the fields

Flash Player's code is 64-bit, AIR's layouts are 32-bit, and the two `CorePlayer` classes do not even have the same
fields. No fixed table can translate one into the other: fields are matched one by one.

`match_fields.py` does it with the functions both have. `field_uses.py` lists which fields of which class each uses, in
both builds; where the counts agree, the sorted offsets pair up, and all functions vote. It goes twice: with the first
matches it can follow the objects that fields point to, too. 26,218 shared functions give 9,690 fields in 2,145 classes.

## fp35lift and its tables

`tables/` has the scripts. `air.py` reads what `$W/facts` says of AIR, and `flash_player.py` tells signatures from the
disassembly; `field_rows.py` finds one field, and `lift_tables.py` has the loop, with a method for each kind of problem
that fp35lift reports. A change that should change nothing has to give the same `fp35.tsv`.

Its folder reads from the outside in: `image.h` (the Flash Player binary), `instructions.h` (arm64), `air.h` (AIR's
bitcode) and `table.h` are what goes in; `lift.h` is a whole run, which `decode.cpp`, `witnesses.cpp` and `lift.cpp`
implement; `function_lifter.*` turns one function into LLVM IR. `usage.h` describes the tables' rows. The lifter is
deterministic: after a change that should change nothing, `fp35.bc` has to have the same bytes.

`fp35lift` is driven by a table with rows of seven kinds (lift, call, result, data, field, sizeof, vtable). Every field
and size has to be witnessed by a function of Flash Player and one of AIR, so a wrong guess is refused rather than
compiled.

`lift_tables.py` writes the table: it runs fp35lift, reads its list of problems, adds rows, and repeats until nothing is
left. The rules it goes by:

- **Types of functions** come from the demangled name and the prologue. The number of spilled arguments tells a method
  from a static function. Results come from what reaches `ret`; a class returned by value has x8 spilled. `GCRef<T>` is
  passed by value as one pointer, `ScriptAtom` by reference, since it has a copy constructor.
- **Fields** come from the matched ones. A field that no shared function has is placed between its neighbours: the only
  one of its size and kind there, or by index in a run of equal ones. `layout_fixes.tsv` has what changed shape, such as
  SParser, where Flash Player 35 has a flag and a bounds field that AIR 32 lacks.
- **Base classes and the collector's wrappers** are followed level by level (`GCMember<T>`, `GCMemberBase<T>`,
  `GCRef<T>`, `T*`), each with its witness.
- **Virtual calls** need the class's virtual table in AIR.
- **Calls that are not lifted** (`calls.tsv`): MMgc's inline functions, which are compiled from avmplus against AIR's
  layouts instead (`avm1_gc.cpp`); printing and the debugger's console do nothing. Debug assertions are logged and the
  code goes on, as in Flash Player.

## The globals

Flash Player defines ActionScript 2's globals by playing a small movie that is built into it. AIR for iOS replaced that
with `InitGlobalsWithoutScript`, which sets up nothing. `movies/copy_movies.py` takes the movie out of Flash Player's
binary at build time, and `avm1.c` plays it.

AIR for iOS also shows "Uncompiled ActionScript ... unsupported on iOS" before it queues a movie's script; an empty
function takes that warning's place.

## Memory that changes hands

The lifted `DefineFunction2` gives `FunctionScriptObject::SetRegisterParameters` a `DebugRegisterRecord` from Flash
Player's own allocator, and AIR's destructor frees it with `free()`, which traps. The call goes to a function of ours
(`calls.tsv`, `avm1_gc.cpp`) that frees the record at once. AIR needs it for the debugger only.

## Speed against the projectors

swf2es's benchmarks (<https://github.com/swf2es/swf2es>, `tests/bench`), compiled here and played in Reflashed
(Chromium) and Flash Player 32's release projectors, medians of 3 runs, 2026-12-26, after the two changes below. Output
was the same in all three. Over the 27 AVM1 sections Reflashed takes a geometric mean of about 2.4 times as long as the
Windows projector (under Wine) and 3.3 times as long as the Linux one. Loops in one script: 2.3 to 6.1 times the Windows
one's time (integer arithmetic 1.9 s against 0.3 s); members and scopes 1.3 to 4.5; calls 1.6 to 2.7; clips 1.2 to 1.5;
frames that run many short handlers 0.6 to 1.0.

Before them the loops took 5 to 27 times as long. About 60% of the time was then `CorePlayer::HandleDoActions`' own,
about 18% in the lifted `SParser` checks, which are calls. Part is the browser's baseline compiler: wasm has no on-stack
replacement, so a loop that never leaves the interpreter stays in it, and Chromium with `--js-flags=--no-liftoff` was
1.5 to 2.3 times as fast.

Ruffle (0.9.0 nightly, 2026-12-26, same Chromium, no GPU) on the same benchmarks: its AVM1 sections that loop are 5 to 9
times as fast as Reflashed's, so the gap is in our interpreter's build and not in what a browser allows. Reflashed is
1.2 to 5.7 times as fast on most ActionScript 3 and drawing benchmarks (`dictionary` is the exception, 1.8 times
slower), and 53 times on `display-readd`. (Ruffle was timed before the two changes below.) Without a GPU, Ruffle's
drawing times are likely worse than on a real machine.

## Reading the frame

fp35lift makes every access to a lifted frame volatile (`usage.h`), so that a callee holding the frame's address and
MMgc's stack scan see what lifted code keeps there. Only the writes are needed for that: the scan and the callees read
memory, which the writes keep up to date, and nothing writes a lifted frame behind LLVM's back (no `setjmp`, no
unwinding into it). The volatile reads kept every value in memory through `HandleDoActions`.
`native/retarget/forward_frame.py` makes the reads plain before `opt -O2` (`freeze` of the result, as a branch on a slot
never written must stay defined). With the same output, the AVM1 benchmarks run 1.4 (`avm1-frames`) to 3.1
(`avm1-members`) times as fast. Doing it after `opt -O2` instead gave a larger `HandleDoActions` frame.

What differs: only the depth at which the browser's own stack overflows, in movies that raise the recursion limit with
`ScriptLimits` and re-enter the interpreter natively. Most shapes get up to 16 levels deeper; `valueOf` re-entry through
`try`/`finally` or `with` ends 2 sooner (360 for 362). A 5 MiB shadow stack gave the same depths, so it is not the
limit. With the default limit of 256, 40 recursion shapes were identical, and 16 were again with `DeadFrame.cpp`.

Much of what the frames then held was never read: the helpers `opt` inlines into `HandleDoActions` bring slots that
nothing looks at, and `SParser`'s readers made dozens of such writes a call. `retarget/passes/DeadFrame.cpp` drops a
write when no call that could collect comes before its slot ends or is written again, so MMgc's scan never sees it (1741
of them). It trusts only the module's own functions, intrinsics and the assert report's `printf`; adding `gc-free.txt`
found 53 more, not worth the dependency. An earlier version did this only in leaf functions and kept them `noinline`.
Medians of 5 runs, this one against that: `avm1-members` and `avm1-loop` 1.2x, `avm1-calls` 1.4x, and
`HandleDoActions`'s object 7% smaller.

Merging the readers into `HandleDoActions` (`alwaysinline`, or without the `noinline`) gave no gain that held up over
repeated runs. A long loop stays in the browser's baseline code, so single runs vary by about 20%: compare medians of
alternating runs.

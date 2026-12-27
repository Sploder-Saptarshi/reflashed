# ActionScript 1 and 2

How AVM1, the virtual machine for ActionScript 1 and 2, was lifted out of Flash Player 35, and how fast it is.

## What AIR has and what it lacks

AIR for iOS still has the objects of ActionScript 1 and 2 (ScriptObject, ScriptThread, ActionContext), many helpers, and
100 of the native functions. It lacks:

- the interpreter itself; `CorePlayer::HandleDoActions` only empties the queue
- 131 of the 231 native functions, among them BitmapData, Sound, MovieClip, drawing and filters
- the script that defines the global objects

The debug build of Flash Player 35 for the Mac has all of this. It comes with symbols (84,266 functions), and it isn't
optimised: arguments are spilled to the stack and getters are real calls. That makes its machine code easy for a program
to read. `fp35lift` turns the functions AIR lacks, and any they call that AIR lacks as well, back into LLVM IR.

## Matching the fields

Flash Player's code is 64-bit and AIR's layouts are 32-bit, and the two `CorePlayer` classes don't even have the same
fields. No fixed table can translate one into the other, so fields are matched one at a time.

`match_fields.py` uses the functions that both players have. `field_uses.py` lists which fields of which class each of
them uses, in both builds. Where the counts agree, the sorted offsets are paired up, and every function gets a vote.
This is done twice, because the first round of matches lets the second follow the objects that fields point to. From
26,218 shared functions it finds 9,690 fields in 2,145 classes.

## The tables

`fp35lift` works from a table with seven kinds of rows: lift, call, result, data, field, sizeof and vtable (`usage.h`
describes them). Every field and size needs a witness, meaning a function in Flash Player and one in AIR that both show
it. A wrong guess is therefore refused instead of compiled.

`lift_tables.py` writes the table. It runs `fp35lift`, reads the list of problems, adds rows, and repeats until none are
left. It goes by these rules:

- **Types of functions** come from the demangled name and the prologue. The number of spilled arguments tells a method
  from a static function. The result type comes from what reaches `ret`; if a class is returned by value, x8 is spilled.
  `GCRef<T>` is passed by value as one pointer. `ScriptAtom` is passed by reference, because it has a copy constructor.
- **Fields** come from the matched ones. A field that no shared function uses is placed between its neighbours, if it is
  the only one of its size and kind there, or by index in a run of equal ones. `layout_fixes.tsv` lists classes that
  changed shape. In SParser, for instance, Flash Player 35 has a flag and a bounds field that AIR 32 lacks.
- **Base classes and the collector's wrappers** (`GCMember<T>`, `GCMemberBase<T>`, `GCRef<T>`, `T*`) are followed level
  by level, each with its own witness.
- **Virtual calls** need the class's virtual table in AIR.
- **Calls that aren't lifted** are in `calls.tsv`. MMgc's inline functions are compiled from avmplus instead, against
  AIR's layouts (`avm1_gc.cpp`). Printing and the debugger's console do nothing. Debug assertions are logged and the
  code carries on, as in Flash Player.

The scripts are in `tables/`. `air.py` reads what `$W/facts` says about AIR, `flash_player.py` works out signatures from
the disassembly, `field_rows.py` finds a single field, and `lift_tables.py` has the loop, with a method for each kind of
problem.

In `fp35lift/`, the input comes from `image.h` (the Flash Player binary), `instructions.h` (arm64), `air.h` (AIR's
bitcode) and `table.h`. `lift.h` describes a whole run, which `decode.cpp`, `witnesses.cpp` and `lift.cpp` implement.
`function_lifter.*` turns one function into LLVM IR.

Both halves are deterministic. After a change that shouldn't change anything, `fp35.tsv` and `fp35.bc` must have the
same bytes as before.

## The global objects

Flash Player defines ActionScript 2's globals by playing a small movie that is built into it. AIR for iOS replaced this
with `InitGlobalsWithoutScript`, which sets up nothing. `movies/copy_movies.py` copies the movie out of Flash Player's
binary at build time, and `avm1.c` plays it.

AIR for iOS also shows the warning "Uncompiled ActionScript ... unsupported on iOS" before it queues a movie's script.
We replaced that with an empty function.

## A record freed by the wrong allocator

The lifted `DefineFunction2` passes `FunctionScriptObject::SetRegisterParameters` a `DebugRegisterRecord` from Flash
Player's own allocator. AIR's destructor frees it with `free()`, which traps. Only the debugger needs the record, so
`calls.tsv` sends the call to a function of ours that frees it at once (`avm1_gc.cpp`).

## Speed

### Compared with Flash Player and Ruffle

We used swf2es's benchmarks (<https://github.com/swf2es/swf2es>, `tests/bench`), compiled here and played in Chromium
and in the release projectors of Flash Player 32. The numbers are medians of 3 runs on 2026-12-26, including the two
improvements described below. All three players printed the same output.

Over the 27 AVM1 sections, Reflashed takes 2.4 times as long as the Windows projector under Wine and 3.3 times as long
as the Linux one (geometric means). Against the Windows projector it depends on what the script does:

| Kind of script                      | Reflashed's time, Windows projector = 1  |
| ----------------------------------- | ---------------------------------------- |
| Loops within one script             | 2.3 to 6.1 (integers: 1.9 s against 0.3) |
| Members and scopes                  | 1.3 to 4.5                               |
| Function calls                      | 1.6 to 2.7                               |
| Movie clips                         | 1.2 to 1.5                               |
| Frames that run many short handlers | 0.6 to 1.0                               |

Before the improvements, loops took 5 to 27 times as long. About 60% of the time was in `CorePlayer::HandleDoActions`
itself and 18% in the lifted `SParser` checks, which are calls. Part of the gap is the browser's baseline compiler.
WebAssembly has no on-stack replacement, so a loop that never leaves the interpreter stays in slow code. With
`--js-flags=--no-liftoff`, Chromium was 1.5 to 2.3 times as fast.

Ruffle (the 0.9.0 nightly of 2026-12-26, in the same Chromium without a GPU) was 5 to 9 times as fast as Reflashed in
the AVM1 sections that loop. So the browser allows more speed than our interpreter's build gets out of it. On most
ActionScript 3 and drawing benchmarks Reflashed was 1.2 to 5.7 times as fast as Ruffle, and 53 times on `display-readd`.
The exception was `dictionary`, where it was 1.8 times slower. Ruffle was measured before our two improvements, and
without a GPU its drawing times are probably worse than on a real computer.

### Plain reads of the frame

`fp35lift` makes every access to a lifted stack frame volatile, so that MMgc's stack scan and any callee that has the
frame's address see what the lifted code keeps there. Only the writes are needed for that. The scan and the callees read
memory, which the writes keep up to date, and nothing writes to a lifted frame behind LLVM's back: there is no `setjmp`
and no unwinding into it. The volatile reads, however, forced every value through memory in all of `HandleDoActions`.

So `native/retarget/forward_frame.py` makes the reads ordinary before `opt -O2` runs. The result is frozen (`freeze`),
because a branch on a slot that was never written has to stay defined. The output is the same, and the AVM1 benchmarks
run 1.4 times (`avm1-frames`) to 3.1 times (`avm1-members`) as fast. Doing it after `opt -O2` gave `HandleDoActions` a
larger frame.

One thing differs: how deep a script can recurse before the browser's own stack overflows. It only matters to movies
that raise the recursion limit with `ScriptLimits` and re-enter the interpreter natively. Most get up to 16 levels
deeper. `valueOf` re-entered through `try`/`finally` or `with` ends 2 levels sooner, at 360 instead of 362. A 5 MiB
shadow stack gave the same depths, so that isn't the limit. With the default limit of 256, all 40 kinds of recursion we
tried were identical. We tried 16 again after the next change, with the same result.

### Dropping writes nobody reads

Much of what the frames then held was never read. The helpers that `opt` inlines into `HandleDoActions` bring stack
slots that nothing looks at, and `SParser`'s readers made dozens of such writes in every call.
`retarget/passes/DeadFrame.cpp` removes a write if no call that could collect garbage comes before its slot is written
again or goes out of use, so that MMgc's scan never sees it. It finds 1741 of them.

It only trusts the module's own functions, intrinsics, and the `printf` of the assert report. Trusting the functions in
`gc-free.txt` too found 53 more, which wasn't worth the dependency.

An earlier version only looked at leaf functions and kept them `noinline`. Compared with that (medians of 5 runs),
`avm1-members` and `avm1-loop` are 1.2 times as fast, `avm1-calls` is 1.4 times as fast, and the object file of
`HandleDoActions` is 7% smaller.

Merging the readers into `HandleDoActions`, with `alwaysinline` or by dropping the `noinline`, brought no gain that held
up over repeated runs.

When you measure this yourself, compare medians of alternating runs. A long loop stays in the browser's baseline code,
and single runs vary by about 20%.

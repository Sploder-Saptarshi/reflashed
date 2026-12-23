#pragma once

inline constexpr char Usage[] =
    R"(fp35lift: functions of the Flash Player 35 macOS arm64 build as armv7-form bitcode.

  fp35lift <macho> <bcdir> <out.bc> <table.tsv>... [--prefix <text>] [--control <opcode>]

Lifts every function a `lift` row names into one module in the form of the
armv7 members in <bcdir>, for retarget/retarget.sh, and prints the arm64
opcodes it lifted. A lifted function is named <prefix><name>; without a prefix it may
have the name of an AIR function only to replace a strong one. Anything the
tables do not cover fails the run, which lists every problem. --control lifts one opcode
wrongly, a seeded wrong rule that a test must reject: an integer it writes or
stores is off by one, a floating-point value it writes or stores has the other
sign, Z is inverted in the flags it sets, and Bcc takes LE as LT.

The frame of a lifted function is memory: every access to it is volatile, so
a callee that holds its address and MMgc's conservative stack scan see what
lifted code keeps there. Registers are not memory, so the run proves that no
register and no flag is read after a call before it is written: only the
frame carries a value across a call. x19-x28 and d8-d15 may only be saved and
restored.

Tables are tab separated `kind key armv7 value witness note`, sorted by kind
then key; the rows of all tables merge. A `*` in a key stands for any text,
and a `*` in the value of that row for the text it stood for.
  lift    key is an FP35 function; one with a `*` lifts each function it matches
          that lifted code calls. value is - for the type of the AIR function
          of that name, or its type as FP35 passes its arguments: an LLVM
          function type, in which `ptr sret` is the result pointer in x8.
          armv7 is - or, where the armv7 function has an i32 for an i64 of
          value (a long), the armv7 type.
  call    key is an FP35 function that lifted code calls. value is trap (it
          does not return: a failed FP35 debug assert), nop, zero (a nop
          that answers 0 or null), probe (the stack probe, which keeps every
          register), or types as in a lift row: the call goes to the function
          of that name that AIR, native/platform or libc defines. A number after
          a parameter's type, as in `i64 24`, is the one constant that lifted
          code may pass for it. A callee without a lift or call row is the
          AIR function of its name. A mangled name is checked against the
          type, and a typed pointer against the parameter it is passed for.
  result  key is an FP35 function, value the FP35 type that its pointer result,
          or the pointer it takes in x8, points to. An i32 result with such a
          row is a one-pointer object returned by value.
  data    key is a variable FP35 imports. value is word: its 8 bytes are the 4
          of the variable of that name here.
  field   key is <FP35 type>+0x<offset>. armv7 is <struct type>:<path>, path being
          the indices of its getelementptr. value is - for the same width, word for an 8-byte
          FP35 integer kept in 4 armv7 bytes, ptr:<FP35 type> for a pointer,
          obj:<FP35 type> for a member object, whose address lifted code may
          take and which at offset 0 is a base class. With armv7 - it is
          base:<FP35 type> at offset 0, a base class that no AIR code names:
          the object is one of that type at the same address; or absent when
          AIR has no such member: loads read 0 and stores are dropped.
  vtable  key is an FP35 type whose first word points to a vtable. armv7 is
          <member>:<vtable>, the vtable that names the type's virtual functions
          in both builds: a virtual call goes to the slot AIR has the FP35
          function's name in.
  sizeof  key is an FP35 type, armv7 its struct type, value its FP35 size: the
          scale of an index register, and the room of one in a frame, which
          the armv7 type must fit.
  The witness of a field or sizeof row is `<FP35 function> <member>:<AIR
  function>`. The FP35 function must access that offset of that type, as the
  typing of its registers shows (or scale an index into the type by that
  size, or keep one of that size in its frame), and the AIR function must
  have a getelementptr on that type and path (or one that indexes the type,
  or an alloca of it). A `~` after the AIR function says that no AIR code
  reads the member, as only the code AIR lacks does: the function then has a
  getelementptr on the type and none on the path. A row with armv7 - has no
  AIR half, and a vtable row is witnessed by an FP35 function alone.
)";

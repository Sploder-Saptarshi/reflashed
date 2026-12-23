// Pixel Bender for the AS3 Shader classes. AIR for iOS ships the shader interpreter (ssmir) but compiles the
// bytecode loader out: ShaderData's bytecode setter does nothing and no shader ever runs. This is that
// loader, with Flash Player's behaviour: Pixel Bender bytecode -> ssmir opcodes, the ShaderData properties
// (inputs, parameters and metadata), the checks before a shader is used, and the instance (opcodes,
// constants, textures) that ssmir runs. Compiled against avmplus's headers (compile-avmplus.sh); replaces
// ShaderDataGlue's stubs (reflashed/retarget/weak-symbols.txt, ir-patches.txt).
#include "avmplus.h"
#include "BuiltinNatives.h"

using namespace avmplus;

typedef unsigned int u32;
typedef unsigned char u8;

extern "C" {
void *malloc(unsigned long);
void free(void *);
u8 *_ZN7shaders13MemAlignAllocElm(long align, unsigned long size);
void _ZN7shaders12MemAlignFreeEPh(u8 *);
void _ZN7avmplus18PlayerScriptObject13checkNullImplEPvPKc(void *self, void *p, const char *name);
void *_ZN7avmplus12ScriptObjectD2Ev(void *);
ClassClosure *_ZN7avmplus17ClassManifestBase13lazyInitClassEj(void *manifest, u32 id);
void _ZN12SurfaceImage15VerifyReadWriteEv(void *);
int _ZNK12SurfaceImage5WidthEv(void *);
int _ZNK12SurfaceImage6HeightEv(void *);
bool _ZN6Canvas8LockBitsEPK5SRECTb(void *, const void *, bool);
void _ZN6Canvas10UnlockBitsEb(void *, bool);
u8 *_ZN6Canvas6MemoryEv(void *);
int _ZNK6Canvas5PitchEv(void *);
}

namespace {

// ---- AIR's layouts
// ----------------------------------------------------------------------------------------------- avmglue
// classes
enum {
  kClsShaderParameter = 231,
  kClsShaderInput = 233,
  kClsBitmapData = 304,
  // builtin classes
  kClsVectorNumber = 14,
  kClsError = 17,
  kClsArgumentError = 28,
  kClsByteArray = 54
};

// ssmir opcode, 20 bytes
struct Op {
  u8 op, flag, mask, tex;
  int dst, a, b;

  union {
    int i;
    float f;
    int c;
  } u;
};

// info: pitch<<8 | channels<<4 | format
struct Texture {
  short w, h;
  int info;
  u8 *data;
};

struct TextureSet {
  Texture t[16];
};

template <class T> T &at(void *p, int off) {
  return *(T *)((char *)p + off);
}

void *builtinManifest(Toplevel *t) {
  return at<void *>(t, 36);
}

void *playerManifest(Toplevel *t) {
  return at<void *>(t, 104);
}

ClassClosure *builtinClass(Toplevel *t, int id) {
  return _ZN7avmplus17ClassManifestBase13lazyInitClassEj(builtinManifest(t), id);
}

ClassClosure *playerClass(Toplevel *t, int id) {
  return _ZN7avmplus17ClassManifestBase13lazyInitClassEj(playerManifest(t), id);
}

void throwArg(Toplevel *t, int id, Stringp name = 0) {
  builtinClass(t, kClsArgumentError)->throwError(id, name);
}

struct Input {  // ShaderInputObject
  ScriptObject *o;

  Input(ScriptObject *x) : o(x) {}

  ScriptObject *input() { return at<ScriptObject *>(o, 16); }

  int &width() { return at<int>(o, 20); }

  int &height() { return at<int>(o, 24); }

  int &channels() { return at<int>(o, 28); }

  int &index() { return at<int>(o, 32); }
};

struct Param {  // ShaderParameterObject
  ScriptObject *o;

  Param(ScriptObject *x) : o(x) {}

  Stringp type() { return at<Stringp>(o, 16); }

  void setType(Stringp s) { MMgc::GC::WriteBarrierRC(&at<Stringp>(o, 16), s); }

  ArrayObject *value() { return at<ArrayObject *>(o, 20); }

  void setValue(ArrayObject *a) { MMgc::GC::WriteBarrierRC(&at<ArrayObject *>(o, 20), a); }

  int &mask() { return at<int>(o, 28); }

  int &slot() { return at<int>(o, 40); }

  int &index() { return at<int>(o, 44); }
};

enum TypeCode {
  kFloat = 1,
  kFloat4 = 4,
  kMat2 = 5,
  kMat3 = 6,
  kMat4 = 7,
  kInt = 8,
  kInt4 = 11,
  kString = 12,
  kBool = 13,
  kBool4 = 16
};

const char *const kTypeName[17] = {0,           "float",     "float2", "float3", "float4", "matrix2x2",
                                   "matrix3x3", "matrix4x4", "int",    "int2",   "int3",   "int4",
                                   0,           "bool",      "bool2",  "bool3",  "bool4"};

// the length through Available(): AIR scrambles the buffer pointer, so the header's inline GetLength() reads
// nonsense
u32 bytesIn(ByteArrayObject *o) {
  ByteArray &b = o->GetByteArray();
  u32 pos = b.GetPosition();
  b.SetPosition(0);
  u32 n = b.Available();
  b.SetPosition(pos);
  return n;
}

int typeCount(int t) {
  if (t >= kFloat && t <= kFloat4) {
    return t;
  }
  if (t == kMat2) {
    return 4;
  }
  if (t == kMat3) {
    return 9;
  }
  if (t == kMat4) {
    return 16;
  }
  if (t >= kInt && t <= kInt4) {
    return t - kInt + 1;
  }
  if (t >= kBool && t <= kBool4) {
    return t - kBool + 1;
  }
  return 0;
}

bool typeIsInt(int t) {
  return t >= kInt;
}

// ---- ssmir opcodes this file names
// -------------------------------------------------------------------------------
enum {
  MOV = 0,
  ADD = 1,
  SUB = 2,
  MUL = 3,
  DIV = 0xc,
  SQRT = 0x14,
  RSQRT = 0x15,
  FEQ = 0x1d,
  FNE = 0x1e,
  FLT = 0x1f,
  FLE = 0x20,
  NOT = 0x34,
  OR = 0x35,
  AND = 0x36,
  XOR = 0x37,
  IEQ = 0x38,
  INE = 0x39,
  ILT = 0x3a,
  ILE = 0x3b,
  CLRZ = 0x3d,
  START = 0x81,
  END = 0x82,
  CONST = 0x83,
  SAMPLE = 0x84,
  COORDX = 0x85,
  COORDY = 0x86,
  OUTPUT = 0x87,
  SELECT = 0x88,
  IF = 0x89,
  ELSE = 0x8a,
  ENDIF = 0x8b
};

int bits(u32 m) {
  int n = 0;
  for (; m; m &= m - 1) {
    n++;
  }
  return n;
}

// i-th component of a write mask
int comp(int i, u32 mask) {
  for (int c = 0; c < 4; c++) {
    if (mask & (8 >> c)) {
      if (!i) {
        return c;
      }
      i--;
    }
  }
  return 0;
}

// i-th component of a swizzle
int swz(int i, u32 s) {
  return s >> ((6 - 2 * i) & 31) & 3;
}

bool isInt(u32 r) {
  return (r & 0x8000) != 0;
}

int R(int r) {
  return r << 2;
}

int T(int i) {
  return i * 4 + 0x60000;
}

int K(int i) {
  return i * 4 + 0x40000;
}

enum { I0 = 0x20000, REGMASK = 0x7ffff };

u32 swap16(u32 v) {
  return (v >> 8 & 0xff) | (v & 0xff) << 8;
}

// ---- the loader
// ----------------------------------------------------------------------------------------------------
struct HBC {
  ScriptObject *data;  // the ShaderData that owns this
  ByteArrayObject *ba;  // only while parse() runs
  Op *ops;
  u32 count, cap;
  int outReg, outMask, outType, firstIf, depth, maxDepth;
  int curType;

  Toplevel *top() { return data->toplevel(); }

  AvmCore *core() { return data->core(); }

  static HBC *create(ScriptObject *d) {
    HBC *h = (HBC *)malloc(sizeof(HBC));
    memset(h, 0, sizeof *h);
    h->data = d;
    h->outReg = h->outMask = -1;
    h->next()->op = START;
    return h;
  }

  void dropOps() {
    free(ops);
    ops = 0;
    count = cap = 0;
  }

  static void destroy(HBC *h) {
    if (h) {
      free(h->ops);
      free(h);
    }
  }

  Op *next() {
    if (count + 1 >= cap) {
      u32 n = cap ? cap * 2 : 32;
      Op *p = (Op *)malloc(n * sizeof(Op));
      memset(p, 0, n * sizeof(Op));
      if (ops) {
        memcpy(p, ops, count * sizeof(Op));
      }
      free(ops);
      ops = p;
      cap = n;
    }
    return &ops[count++];
  }

  void emit3(int op, int dst, int a, int b) {
    Op *o = next();
    o->op = op;
    o->dst = dst;
    o->a = a;
    o->b = b;
  }

  void emit(int op, int dst, int a) { emit3(op, dst, a, dst); }

  // ---- reading the bytecode (reads past the end throw EOFError, as ByteArray's own reads do)
  u8 rd8() { return ba->GetByteArray().ReadU8(); }

  u32 rd32() { return ba->GetByteArray().ReadU32(); }

  int rd16be() { return (int)swap16(ba->GetByteArray().ReadU16()); }

  float rdFloat() { return ba->GetByteArray().ReadFloat(); }

  void seek(int d) { ba->GetByteArray().SetPosition(ba->GetByteArray().GetPosition() + d); }

  Stringp rdStr() {
    u32 pos = ba->GetByteArray().GetPosition(), n = 0;
    for (;; n++) {
      if (!ba->GetByteArray().Available()) {
        return 0;
      }
      if (!rd8()) {
        break;
      }
    }
    ba->GetByteArray().SetPosition(pos);
    return ba->readUTFBytes(n + 1);
  }

  // ---- the ShaderData properties
  void set(ScriptObject *o, Stringp key, Atom v) { o->setAtomProperty(core()->internString(key)->atom(), v); }

  void setNamed(ScriptObject *o, Stringp s) {
    o->setAtomProperty(core()->internStringLatin1("name")->atom(), core()->internString(s)->atom());
  }

  ScriptObject *getOrCreate(Stringp name, int cls, bool store) {
    Atom key = core()->internString(name)->atom();
    ClassClosure *c = playerClass(top(), cls);
    if (data->hasAtomProperty(key)) {
      Atom v = data->getAtomProperty(key);
      if (!c->isTypeImpl(v)) {
        throwArg(top(), 2004);
      }
      return AvmCore::atomToScriptObject(v);
    }
    ScriptObject *o = c->constructObject();
    if (store) {
      data->setAtomProperty(key, o->atom());
    }
    return o;
  }

  void addMeta(Stringp key, int i, Stringp s) {
    if (key) {
      set(data, key, s ? s->atom() : core()->intToAtom(i));
    }
  }

  void addParameterMeta(Stringp param, Stringp key, Stringp s) {
    if (!param) {
      return;
    }
    ScriptObject *p = getOrCreate(param, kClsShaderParameter, false);
    setNamed(p, param);
    if (key && s) {
      set(p, key, s->atom());
    }
  }

  void addInput(Stringp name, int index, int channels) {
    if (!name) {
      return;
    }
    Input in(getOrCreate(name, kClsShaderInput, true));
    setNamed(in.o, name);
    in.index() = index;
    in.channels() = channels;
  }

  void addParameter(Stringp name, int mask, int type, int slot, int index) {
    Param p(getOrCreate(name, kClsShaderParameter, false));
    setNamed(p.o, name);
    p.mask() = mask;
    p.slot() = slot;
    p.index() = index;
    if (type > 0 && type <= kBool4 && kTypeName[type]) {
      p.setType(core()->internStringLatin1(kTypeName[type]));
    }
    set(data, name, p.o->atom());
  }

  void setParameter(Stringp name, int type, const float *f, const int *n, Stringp key) {
    ScriptObject *p = getOrCreate(name, kClsShaderParameter, false);
    int cnt = typeCount(type);
    ArrayObject *a = top()->arrayClass()->newArray(cnt);
    for (int i = 0; i < cnt; i++) {
      a->setUintProperty(i, typeIsInt(type) ? core()->intToAtom(n[i]) : core()->doubleToAtom(f[i]));
    }
    if (key) {
      set(p, key, a->atom());
    } else {
      Param(p).setValue(a);
    }
  }

  // ---- matrix arithmetic. A matrix2x2 is one register (4 components); larger ones take a register per
  // column
  int M(int mat, int r, int col, int row) { return mat == 1 ? R(r) + col * 2 + row : R(r + col) + row; }

  void matMul(int mat, int dst, int src) {
    int n = mat + 1;
    for (int i = 0; i < n; i++) {
      for (int j = 0; j < n; j++) {
        int t = mat == 1 ? T(0) + i * 2 + j : T(i) + j;
        for (int k = 0; k < n; k++) {
          int d = k ? t + 1 : t;
          emit(MOV, d, M(mat, src, i, k));
          emit(MUL, d, M(mat, dst, k, j));
          if (k) {
            emit(ADD, t, t + 1);
          }
        }
      }
    }
    for (int i = 0; i < n; i++) {
      for (int j = 0; j < n; j++) {
        emit(MOV, M(mat, dst, i, j), mat == 1 ? T(0) + i * 2 + j : T(i) + j);
      }
    }
  }

  // dst (a vector) = dst * src, or src * dst when `left`
  void vecMat(u32 mask, int mat, int dst, int src, bool left) {
    int n = mat + 1;
    for (int i = 0; i < n; i++) {
      for (int j = 0; j < n; j++) {
        int v = R(dst) + comp(j, mask), m = left ? M(mat, src, j, i) : M(mat, src, i, j);
        emit(MOV, T(0) + i + j, mat == 1 ? v : m);
        emit(MUL, T(0) + i + j, mat == 1 ? m : v);
      }
      for (int j = 1; j < n; j++) {
        emit(ADD, T(0) + i, T(0) + i + j);
      }
    }
    for (int i = 0; i < n; i++) {
      emit(MOV, R(dst) + comp(i, mask), T(0) + i);
    }
  }

  bool simple(u32 op, u32 dst, u32 mask, u32 mat, u32 src, u32 sw) {
    static const u8 fop[0x20] = {0,    1,    2,   3,    0xc,  4,    10,   8,    7,    5,    6,
                                 9,    0xd,  0xe, 0xf,  0x10, 0x11, 0x12, 0x16, 0x17, 0x18, 0x19,
                                 0x14, 0x15, 0xb, 0x13, 0x1a, 0x1b, 0x1c, 0,    0x21, 0x3c};
    if (mat) {
      if (mask) {
        return false;
      }
      if (op == 0x20) {
        matMul(mat, dst, src);
        return true;
      }
      if (!(op >= 1 && op <= 4) && op != 0x1d) {
        return false;
      }
      for (u32 i = 0; i <= mat; i++) {
        for (u32 j = 0; j <= mat; j++) {
          emit(fop[op], M(mat, dst, i, j), M(mat, src, i, j));
        }
      }
      return true;
    }
    int o = op < 0x20 ? fop[op] : 0;
    bool di = false, si = false;
    switch (op) {
    case 1:
    case 2:
    case 3:
    case 5:
      if (isInt(dst)) {
        o = op == 5 ? 0x33 : 0x30 + op - 1;
        di = si = true;
      }
      break;
    case 0x1e:
    case 0x37: di = true; break;
    case 0x1f: si = true; break;
    case 0x39: di = si = true; break;
    }
    if (op == 0x1d) {
      if (isInt(dst) != isInt(src)) {
        return false;
      }
    } else if (isInt(dst) != di || isInt(src) != si) {
      return false;
    }
    for (int i = 0; i < bits(mask); i++) {
      emit(o, R(dst) + comp(i, mask), R(src) + swz(i, sw));
    }
    return true;
  }

  // the constants of a parameter of type t in register r
  void paramConsts(int t, u32 r, u32 mask) {
    int n = typeCount(t);
    for (int i = 0; i < n; i++) {
      int d = R(r) + (t == kMat2 || t == kMat4 ? i : t == kMat3 ? i / 3 * 4 + i % 3 : comp(i, mask));
      emit3(CONST, d, 1, d);
    }
  }

  bool parse() {
    int constants = 0, params = 0, textures = 0;
    // the parameter the metadata that follows belongs to
    Stringp param = 0;
    u32 paramSlot = 0;
    u32 elseSeen[4096 / 32];
    memset(elseSeen, 0, sizeof elseSeen);
    while (ba->GetByteArray().Available()) {
      u32 w0 = rd32(), w1 = rd32();
      u32 op = w0 >> 24, dst = swap16(w0 >> 8), mask = w0 >> 4 & 15, mat = w0 >> 2 & 3, n = (w0 & 3) + 1;
      u32 src = swap16(w1 >> 16), sw = w1 >> 8 & 0xff;
      if (op < 0x34) {
        if (mat) {
          if (isInt(src) || isInt(dst)) {
            return false;
          }
        } else if (op == 0x32) {
          if (constants > 0x20000) {
            return false;
          }
        } else if (op == 0x24) {
          if (bits(mask) != 1) {
            return false;
          }
        } else if (op == 0x30 || op == 0x31) {
          if (n != 2) {
            return false;
          }
        } else if (op == 0x33) {
          if (n != 1) {
            return false;
          }
        } else if (bits(mask) != (int)n) {
          return false;
        }
      }
      int d0 = R(dst) + comp(0, mask);
#define DST(i) (R(dst) + comp(i, mask))
#define SRC(i) (R(src) + swz(i, sw))
      switch (op) {
      case 0: break;
      default:
        if (!(op <= 0x20 || op == 0x37 || op == 0x39)) {
          return false;
        }
        if (!simple(op, dst, mask, mat, src, sw)) {
          return false;
        }
        break;
      case 0x21:
      case 0x22:
        if (bits(mask) != (int)mat + 1) {
          return false;
        }
        if (mat) {
          vecMat(mask, mat, dst, src, op == 0x22);
        }
        break;
      case 0x23:  // normalize
        if (isInt(src) || isInt(dst) || n == 1) {
          return false;
        }
        emit(MOV, T(0), SRC(0));
        emit(MUL, T(0), SRC(0));
        for (u32 i = 1; i < n; i++) {
          emit(MOV, T(0) + 1, SRC(i));
          emit(MUL, T(0) + 1, SRC(i));
          emit(ADD, T(0), T(0) + 1);
        }
        emit(RSQRT, T(0), T(0));
        for (u32 i = 0; i < n; i++) {
          emit(MOV, DST(i), SRC(i));
          emit(MUL, DST(i), T(0));
        }
        break;
      case 0x24:
      case 0x25:  // length, distance
        if (mat || isInt(src) || isInt(dst) || n == 1) {
          return false;
        }
        if (op == 0x25) {
          emit(SUB, d0, SRC(0));
          emit(MUL, d0, d0);
          for (u32 i = 1; i < n; i++) {
            emit(MOV, T(0), DST(i));
            emit(SUB, T(0), SRC(i));
            emit(MUL, T(0), T(0));
            emit(ADD, d0, T(0));
          }
        } else {
          emit(MOV, d0, SRC(0));
          emit(MUL, d0, SRC(0));
          for (u32 i = 1; i < n; i++) {
            emit(MOV, T(0), SRC(i));
            emit(MUL, T(0), SRC(i));
            emit(ADD, d0, T(0));
          }
        }
        emit(SQRT, d0, d0);
        break;
      case 0x26:  // dot
        if (mat || isInt(src) || isInt(dst)) {
          return false;
        }
        emit(MUL, d0, SRC(0));
        for (u32 i = 1; i < n; i++) {
          emit(MOV, T(0), DST(i));
          emit(MUL, T(0), SRC(i));
          emit(ADD, d0, T(0));
        }
        break;
      case 0x27:  // cross
        if (mat || isInt(src) || isInt(dst) || n != 3) {
          return false;
        }
        emit(MOV, T(0), DST(1));
        emit(MUL, T(0), SRC(2));
        emit(MOV, T(1), DST(2));
        emit(MUL, T(1), SRC(1));
        emit(SUB, T(0), T(1));
        emit(MOV, T(1), DST(2));
        emit(MUL, T(1), SRC(0));
        emit(MOV, T(2), DST(0));
        emit(MUL, T(2), SRC(2));
        emit(SUB, T(1), T(2));
        emit(MOV, T(2), DST(0));
        emit(MUL, T(2), SRC(1));
        emit(MOV, T(3), DST(1));
        emit(MUL, T(3), SRC(0));
        emit(SUB, T(2), T(3));
        for (int i = 0; i < 3; i++) {
          emit(MOV, DST(i), T(i));
        }
        break;
      case 0x28:
      case 0x29: {  // equal, not equal: every component, into the integer register i0
        bool eq = op == 0x28;
        if (!mat) {
          if (isInt(src) != isInt(dst)) {
            return false;
          }
          for (int i = 0; i < bits(mask); i++) {
            emit(MOV, T(0), DST(i));
            // always the first source component, as Flash does
            emit(isInt(src) ? (eq ? IEQ : INE) : (eq ? FEQ : FNE), T(0), SRC(0));
            emit(i == 0 ? MOV : eq ? AND : OR, I0, T(0));
          }
        } else {
          bool first = true;
          for (u32 i = 0; i <= mat; i++) {
            for (u32 j = 0; j <= mat; j++) {
              emit(MOV, T(0), M(mat, dst, i, j));
              // Flash's bug, kept: comparing matrices for inequality stops after a first compare (per column
              // for a matrix3x3) and never stores the result
              if (!eq) {
                emit(FNE, T(0), M(mat, src, i, j));
                if (mat != 2) {
                  i = mat;
                }
                break;
              }
              emit(FEQ, T(0), M(mat, src, i, j));
              emit(first ? MOV : AND, I0, T(0));
              first = false;
            }
          }
        }
        break;
      }
      case 0x2a:
      case 0x2b:
      case 0x3b:
      case 0x3c: {  // component-wise compares, into i0
        if (mat || isInt(src) != isInt(dst)) {
          return false;
        }
        bool in = isInt(src);
        int o = op == 0x2a   ? (in ? ILT : FLT)
                : op == 0x2b ? (in ? ILE : FLE)
                : op == 0x3b ? (in ? IEQ : FEQ)
                             : (in ? INE : FNE);
        for (int i = 0; i < bits(mask); i++) {
          emit(MOV, I0 + i, DST(i));
          emit(o, I0 + i, SRC(i));
        }
        break;
      }
      case 0x2c:
      case 0x2d:
      case 0x2e:
      case 0x2f: {  // not, and, or, xor
        if (mat || !isInt(src) || !isInt(dst) || n != 1) {
          return false;
        }
        static const u8 lop[4] = {NOT, AND, OR, XOR};
        emit(lop[op - 0x2c], d0, SRC(0));
        break;
      }
      case 0x30:
      case 0x31: {  // sample nearest, linear
        if (isInt(dst)) {
          return false;
        }
        int tex = w1 & 0xff;
        Op *o = next();
        o->op = SAMPLE;
        o->dst = R(dst);
        o->a = SRC(0);
        o->b = SRC(1);
        o->tex = tex + 1;
        o->mask = mask;
        o->flag = op == 0x31;
        if (tex + 1 > textures) {
          textures = tex + 1;
        }
        break;
      }
      case 0x32: {  // constant: reuse one with the same value

        union {
          u32 i;
          float f;
        } v;

        v.i = isInt(dst) ? src : w1;
        int c = K(constants);
        bool found = false;
        for (u32 i = 0; i < count && !found; i++) {
          if (ops[i].op == CONST && ops[i].a == 0 &&
              (isInt(dst) ? (u32)ops[i].u.i == v.i : ops[i].u.f == v.f)) {
            c = ops[i].dst;
            found = true;
          }
        }
        if (!found) {
          Op *o = next();
          o->op = CONST;
          o->dst = c;
          o->u.i = v.i;
          constants++;
        }
        for (int i = 0; i < 4; i++) {
          if (mask & (8 >> i)) {
            emit(MOV, R(dst) + i, c);
          }
        }
        break;
      }
      case 0x33: {  // select
        u32 x = rd32(), y = rd32(), xr = swap16(x >> 16), yr = swap16(y >> 16), xs = x >> 8 & 0xff,
            ys = y >> 8 & 0xff;
        u32 cnt = (x >> 6 & 3) + 1;
        if (!isInt(src) || cnt != (y >> 6 & 3) + 1) {
          return false;
        }
        if (!mat) {
          if (isInt(xr) != isInt(yr) || isInt(xr) != isInt(dst)) {
            return false;
          }
          u32 last = swz(n - 1, sw);
          for (u32 i = n; i < cnt; i++) {
            sw |= last << (6 - 2 * i);
          }
          for (u32 i = 0; i < cnt; i++) {
            emit3(SELECT, DST(i), SRC(i), R(xr) + swz(i, xs));
            ops[count - 1].u.c = R(yr) + swz(i, ys);
          }
        } else {
          if (!isInt(xr) || !isInt(yr)) {
            return false;
          }
          for (u32 i = 0; i <= mat; i++) {
            for (u32 j = 0; j <= mat; j++) {
              // only four components exist; larger indices read as the first
              int k = mat == 2 ? i : i * (mat + 1) + j;
              emit3(SELECT, k < 4 ? DST(k) : R(dst), k < 4 ? SRC(k) : R(src), M(mat, xr, i, j));
              ops[count - 1].u.c = M(mat, yr, i, j);
            }
          }
        }
        break;
      }
      case 0x34:  // if
        if (!firstIf) {
          firstIf = count;
        }
        if (++depth > maxDepth) {
          maxDepth = depth;
        }
        if (depth > 4096) {
          return false;
        }
        elseSeen[(depth - 1) / 32] &= ~(1u << ((depth - 1) & 31));
        if (!isInt(src)) {
          return false;
        }
        emit3(IF, SRC(0), 0, SRC(0));
        break;
      case 0x35:  // else
        if (depth < 1 || (elseSeen[(depth - 1) / 32] >> ((depth - 1) & 31) & 1)) {
          return false;
        }
        emit3(ELSE, 0, 0, 0);
        elseSeen[(depth - 1) / 32] |= 1u << ((depth - 1) & 31);
        break;
      case 0x36:  // endif
        emit3(ENDIF, 0, 0, 0);
        if (depth < 1) {
          return false;
        }
        depth--;
        break;
      case 0x38:
      case 0x3a:  // int, bool -> float
        if (!isInt(src) || isInt(dst)) {
          return false;
        }
        for (int i = 0; i < bits(mask); i++) {
          emit(XOR, DST(i), DST(i));
          emit(op == 0x3a ? INE : FNE, DST(i), SRC(i));
        }
        break;
      case 0x3d:
      case 0x3e:  // any, all
        if (!isInt(src) || !isInt(dst)) {
          return false;
        }
        emit(MOV, d0, SRC(0));
        for (int i = 1; i < bits(mask); i++) {
          emit(op == 0x3d ? OR : CLRZ, d0, SRC(i));
        }
        break;

      case 0xa0:
      case 0xa2: {  // metadata of the shader (0xa0) or of the last parameter (0xa2)
        seek(-7);
        int type = rd8();
        Stringp key = rdStr();
        if (type == kString) {
          Stringp s = rdStr();
          if (op == 0xa2) {
            addParameterMeta(param, key, s);
          } else {
            addMeta(key, 0, s);
          }
        } else if (op == 0xa0) {
          if (type != kInt) {
            return false;
          }
          addMeta(key, rd16be(), 0);
        } else if (int cnt = typeCount(type)) {
          float f[16];
          int v[16];
          for (int i = 0; i < cnt; i++) {
            if (typeIsInt(type)) {
              v[i] = rd16be();
            } else {
              f[i] = rdFloat();
            }
          }
          if (!param) {
            break;
          }
          if (key && key->equalsLatin1("defaultValue")) {
            setParameter(param, type, f, v, 0);
            for (int i = 0; i < cnt && paramSlot + i < cap; i++) {
              if (typeIsInt(type)) {
                ops[paramSlot + i].u.i = v[i];
              } else {
                ops[paramSlot + i].u.f = f[i];
              }
            }
          }
          setParameter(param, type, f, v, key);
        }
        break;
      }
      case 0xa1: {  // a parameter: in, out, or the _OutCoord input
        seek(-7);
        int qual = rd8(), type = rd8();
        if (type == kString) {
          return false;
        }
        u32 reg = rd16be(), m = rd8() & 15;
        Stringp name = rdStr();
        if (!name) {
          break;
        }
        param = name;
        if (name->equalsLatin1("_OutCoord")) {
          if (qual != 1 || type != 2) {
            return false;
          }
          if (bits(m) > 0) {
            emit(COORDX, R(reg) + comp(0, m), 0);
          }
          if (bits(m) > 1) {
            emit(COORDY, R(reg) + comp(1, m), 0);
          }
        } else if (qual == 2) {
          outReg = R(reg);
          outMask = m;
          outType = type;
        } else {
          addParameter(name, m, type, count, params++);
          paramSlot = count;
          paramConsts(type, reg, m);
        }
        break;
      }
      case 0xa3: {  // a texture input
        seek(-7);
        int index = rd8(), channels = rd8();
        addInput(rdStr(), index, channels);
        break;
      }
      case 0xa4: {  // the kernel's name
        seek(-7);
        Stringp s = ba->readUTFBytes(rd16be());
        if (s) {
          setNamed(data, s);
        }
        break;
      }
      case 0xa5: {  // version
        seek(-7);
        u32 v = rd8();
        v |= rd8() << 8;
        v |= rd8() << 16;
        v |= rd8() << 24;
        if (v != 1) {
          return false;
        }
        break;
      }
      }
    }
    if (depth > 0 || outReg < 0 || outType < kFloat || outType > kFloat4) {
      return false;
    }
    Op *o = next();
    o->op = OUTPUT;
    o->dst = outReg;
    o->mask = outMask;
    next()->op = END;
    ops[0].dst = count;
    ops[0].a = outType;
    ops[0].b = collapse();
    ops[0].u.i = textures;
    if (firstIf) {
      ops[firstIf].a = maxDepth;
    }
    return true;
  }

#undef DST
#undef SRC

  // Renumber the registers in use as 0..n-1, in ascending order; returns n
  int collapse() {
    // a bit per register, then the count of those before each word
    u32 *used = (u32 *)malloc((REGMASK + 1 + 32) / 8 + 4), *rank;
    int words = (REGMASK + 1 + 32) / 32;
    memset(used, 0, words * 4);
    rank = (u32 *)malloc(words * 4);
#define MARK(r) (used[((r) & REGMASK) >> 5] |= 1u << ((r) & 31))
#define NUM(r) \
  ((r) = rank[((r) & REGMASK) >> 5] + bits(used[((r) & REGMASK) >> 5] & ((1u << ((r) & 31)) - 1)))
    for (u32 i = 0; i < count; i++) {
      Op &o = ops[i];
      switch (o.op) {
      case 0x80:
      case START:
      case END:
      case ELSE:
      case ENDIF: break;
      case SELECT: MARK(o.u.c);
      case SAMPLE: MARK(o.a); MARK(o.b);
      case OUTPUT:
        for (int k = 0; k < 4; k++) {
          MARK(o.dst + k);
        }
        break;
      default: MARK(o.a); MARK(o.b);
      case CONST:
      case COORDX:
      case COORDY:
      case IF: MARK(o.dst);
      }
    }
    u32 n = 0;
    for (int i = 0; i < words; i++) {
      rank[i] = n;
      n += bits(used[i]);
    }
    for (u32 i = 0; i < count; i++) {
      Op &o = ops[i];
      switch (o.op) {
      case 0x80:
      case START:
      case END:
      case ELSE:
      case ENDIF: break;
      case CONST:
        NUM(o.dst);
        o.a = 0;
        break;
      case COORDX:
      case COORDY:
      case OUTPUT:
      case IF: NUM(o.dst); break;
      case SELECT: NUM(o.u.c);
      default:
        NUM(o.dst);
        NUM(o.a);
        NUM(o.b);
      }
    }
#undef MARK
#undef NUM
    free(used);
    free(rank);
    return n;
  }

  // ---- checks before a shader is used. `implicit`: how many inputs the player supplies itself (blend: 2,
  // filter: 1)
  void verify(bool output, int implicit, bool alpha) {
    Toplevel *t = top();
    if (!ops) {
      throwArg(t, 2004);
      return;
    }
    if (output) {
      int ty = ops[0].a;
      if (alpha ? ty != 4 : ty != 3 && ty != 4) {
        throwArg(t, 2162);
      }
    }
    int found = 0;
    ClassClosure *cls = playerClass(t, kClsShaderInput);
    for (int i = data->nextNameIndex(0); i; i = data->nextNameIndex(i)) {
      Atom v = data->nextValue(i);
      if (v == undefinedAtom) {
        break;
      }
      if (!cls->isTypeImpl(v)) {
        continue;
      }
      Input in(AvmCore::atomToScriptObject(v));
      Stringp name = core()->string(data->nextName(i));
      if (implicit && in.index() < implicit) {
        found++;
        if (alpha ? in.channels() != 4 : in.channels() != 3 && in.channels() != 4) {
          throwArg(t, 2163, name);
        }
        continue;
      }
      Atom src = in.input() ? in.input()->atom() : nullObjectAtom;
      if (playerClass(t, kClsBitmapData)->isTypeImpl(src)) {
        found++;
        continue;
      }
      bool bytes = builtinClass(t, kClsByteArray)->isTypeImpl(src),
           vec = !bytes && builtinClass(t, kClsVectorNumber)->isTypeImpl(src);
      if (!bytes && !vec) {
        throwArg(t, 2164, name);
        continue;
      }
      found++;
      int w = in.width(), h = in.height(), ch = in.channels();
      if (w < 1 || h < 1) {
        throwArg(t, 2166, name);
      }
      if (w > 0x2000 || h > 0x2000 || ch > 4) {
        throwArg(t, 2177, name);
      }
      u32 need = (u32)w * h * ch, have = bytes ? bytesIn((ByteArrayObject *)in.input()) / 4
                                               : ((DoubleVectorObject *)in.input())->get_length();
      if (have < need) {
        throwArg(t, 2165, name);
      }
    }
    if (implicit && found < implicit) {
      throwArg(t, 2167);
    }
    if ((u32)found < (u32)ops[0].u.i) {
      throwArg(t, 2167);
    }
    if (found > 16) {
      throwArg(t, 2004);
    }
  }

  // ---- what a run needs: the parameters' values as constants, the inputs as textures
  void readParameters() {
    ClassClosure *cls = playerClass(top(), kClsShaderParameter);
    for (int i = data->nextNameIndex(0); i; i = data->nextNameIndex(i)) {
      Atom v = data->nextValue(i);
      if (v == undefinedAtom) {
        break;
      }
      if (!cls->isTypeImpl(v)) {
        continue;
      }
      Param p(AvmCore::atomToScriptObject(v));
      int type = 0;
      for (int k = 1; k <= kBool4 && p.type(); k++) {
        if (kTypeName[k] && p.type()->equalsLatin1(kTypeName[k])) {
          type = k;
        }
      }
      u32 n = typeCount(type), slot = p.slot();
      if (slot + n > count) {
        return;
      }
      for (u32 k = 0; k < n; k++) {
        Op &o = ops[slot + k];
        if (o.op != CONST) {
          continue;
        }
        ArrayObject *a = p.value();
        o.u.i = 0;
        if (a && a->hasUintProperty(k)) {
          Atom e = a->getUintProperty(k);
          if (!AvmCore::isNumber(e)) {
            throwArg(top(), 2004);
          }
          if (typeIsInt(type)) {
            o.u.i = AvmCore::integer(e);
          } else {
            o.u.f = (float)AvmCore::number(e);
          }
        }
      }
    }
  }

  static void freeTextures(TextureSet *s) {
    if (!s) {
      return;
    }
    for (int i = 0; i < 16; i++) {
      if (s->t[i].data) {
        _ZN7shaders12MemAlignFreeEPh(s->t[i].data);
      }
    }
    free(s);
  }

  void fail(TextureSet *s, int id) {
    freeTextures(s);
    builtinClass(top(), kClsError)->throwError(id);
  }

  static u8 *alloc(u32 pitch, u32 h) {
    unsigned long long n = (unsigned long long)pitch * h + 4;
    return n >> 31 ? 0 : _ZN7shaders13MemAlignAllocElm(16, (unsigned long)n);
  }

  TextureSet *readInputs() {
    Toplevel *t = top();
    ClassClosure *cls = playerClass(t, kClsShaderInput);
    TextureSet *s = (TextureSet *)malloc(sizeof(TextureSet));
    memset(s, 0, sizeof *s);
    for (int i = data->nextNameIndex(0); i; i = data->nextNameIndex(i)) {
      Atom v = data->nextValue(i);
      if (v == undefinedAtom) {
        break;
      }
      if (!cls->isTypeImpl(v)) {
        continue;
      }
      Input in(AvmCore::atomToScriptObject(v));
      if ((u32)in.index() > 14) {
        return s;
      }
      if (!in.input()) {
        continue;
      }
      Atom src = in.input()->atom();
      Texture &tx = s->t[in.index() + 1];
      if (tx.data) {
        continue;
      }
      if (playerClass(t, kClsBitmapData)->isTypeImpl(src)) {
        // BitmapDataObject's SurfaceImage; its Canvas is at 256
        void *image = at<void *>(in.input(), 40);
        if (image) {
          _ZN12SurfaceImage15VerifyReadWriteEv(image);
        }
        void *canvas = image ? at<void *>(image, 256) : 0;
        if (!canvas || !_ZNK6Canvas5PitchEv(canvas)) {
          freeTextures(s);
          throwArg(t, 2015);
          return 0;
        }
        _ZN6Canvas8LockBitsEPK5SRECTb(canvas, 0, false);
        int w = _ZNK12SurfaceImage5WidthEv(image), h = _ZNK12SurfaceImage6HeightEv(image),
            pitch = _ZNK6Canvas5PitchEv(canvas);
        int row = pitch < 0 ? -pitch : pitch;
        u8 *px = _ZN6Canvas6MemoryEv(canvas), *d = px ? alloc(row, h) : 0;
        if (!d) {
          _ZN6Canvas10UnlockBitsEb(canvas, false);
          fail(s, 1000);
          return 0;
        }
        // Canvas::Inverted: rows stored from the last to the first
        bool inverted = (*(bool (***)(void *))canvas)[6](canvas);
        for (int y = 0; y < h; y++) {
          memcpy(d + y * row, px + (inverted ? h - 1 - y : y) * row, row);
        }
        tx.w = w;
        tx.h = h;
        tx.info = row << 8 | 4 << 4;
        tx.data = d;
        _ZN6Canvas10UnlockBitsEb(canvas, false);
        continue;
      }
      bool bytes = builtinClass(t, kClsByteArray)->isTypeImpl(src);
      if (!bytes && !builtinClass(t, kClsVectorNumber)->isTypeImpl(src)) {
        continue;
      }
      int w = in.width(), h = in.height(), ch = in.channels(), row = (w * 4 * ch + 15) & ~15;
      u8 *d = alloc(row, h);
      if (!d) {
        fail(s, 1000);
        return 0;
      }
      tx.w = w;
      tx.h = h;
      tx.info = row << 8 | (ch & 15) << 4 | 2;
      tx.data = d;
      if (bytes) {
        ByteArray &b = ((ByteArrayObject *)in.input())->GetByteArray();
        b.SetPosition(0);
        for (int y = 0; y < h; y++) {
          for (int x = 0; x < w * ch; x++) {
            ((float *)(d + y * row))[x] = b.ReadFloat();
          }
        }
      } else {
        DoubleVectorObject *vo = (DoubleVectorObject *)in.input();
        u32 k = 0;
        for (int y = 0; y < h; y++) {
          for (int x = 0; x < w * ch; x++) {
            ((float *)(d + y * row))[x] = (float)vo->getUintPropertyFast(k++);
          }
        }
      }
    }
    return s;
  }
};

// ShaderRenderInstance: counted by AIR's VanillaRC::RCPtr, which calls the vtable's second slot when the last
// one goes
struct Instance;
typedef void (*Dtor)(Instance *);

struct Instance {
  const Dtor *vt;
  int rc;
  int count;
  Op *ops;
  TextureSet *tex;
};

void instanceD1(Instance *r) {
  free(r->ops);
  HBC::freeTextures(r->tex);
  r->ops = 0;
  r->tex = 0;
}

void instanceD0(Instance *r) {
  instanceD1(r);
  free(r);
}

const Dtor kInstanceVt[2] = {instanceD1, instanceD0};

Instance *newInstance(const Op *ops, int count) {
  Instance *r = (Instance *)malloc(sizeof(Instance));
  r->vt = kInstanceVt;
  r->rc = 0;
  r->count = count;
  r->tex = 0;
  r->ops = (Op *)malloc(count * sizeof(Op));
  memcpy(r->ops, ops, count * sizeof(Op));
  return r;
}

HBC *&hbcOf(ScriptObject *d) {
  return at<HBC *>(d, 16);
}

void check(ScriptObject *d, bool output, int implicit, bool alpha) {
  if (hbcOf(d)) {
    hbcOf(d)->verify(output, implicit, alpha);
  }
}

}  // namespace

extern "C" {

void _ZN7avmplus16ShaderDataObject12_setByteCodeEPNS_15ByteArrayObjectE(ScriptObject *d,
                                                                        ByteArrayObject *ba) {
  _ZN7avmplus18PlayerScriptObject13checkNullImplEPvPKc(d, ba, "byteCode");
  HBC::destroy(hbcOf(d));
  HBC *h = hbcOf(d) = HBC::create(d);
  h->ba = ba;
  ba->GetByteArray().SetEndian(kBigEndian);
  ba->GetByteArray().SetPosition(0);
  bool ok = h->parse();
  h->ba = 0;
  if (!ok) {
    h->dropOps();
    throwArg(d->toplevel(), 2004);
  }
}

void _ZN7avmplus16ShaderDataObject14VerifyForBlendEv(ScriptObject *d) {
  check(d, true, 2, true);
}

void _ZN7avmplus16ShaderDataObject13VerifyForFillEv(ScriptObject *d) {
  check(d, true, 0, false);
}

void _ZN7avmplus16ShaderDataObject15VerifyForFilterEv(ScriptObject *d) {
  check(d, true, 1, true);
}

void _ZN7avmplus16ShaderDataObject15VerifyForRunnerEb(ScriptObject *d, bool bitmap) {
  check(d, bitmap, 0, false);
}

void *_ZN7avmplus16ShaderDataObject20CreateRenderInstanceEbb(ScriptObject *d, bool, bool precise) {
  HBC *h = hbcOf(d);
  if (!h || !h->ops) {
    return 0;
  }
  h->readParameters();
  TextureSet *tex = h->readInputs();
  Instance *r = newInstance(h->ops, h->count);
  r->ops[0].flag = precise;
  r->tex = tex;
  return r;
}

void *_ZN7avmplus20ShaderRenderInstance9DuplicateEv(Instance *o) {
  Instance *r = newInstance(o->ops, o->count);
  r->tex = (TextureSet *)malloc(sizeof(TextureSet));
  memcpy(r->tex, o->tex, sizeof(TextureSet));
  for (int i = 0; i < 16; i++) {
    Texture &t = r->tex->t[i];
    if (!t.data) {
      continue;
    }
    u32 row = t.info >> 8;
    u8 *s = t.data;
    t.data = HBC::alloc(row, t.h);
    if (t.data) {
      memcpy(t.data, s, row * t.h);
    }
  }
  return r;
}

// ScriptObject's destructor, as ShaderDataObject's calls it
void *reflashed_shaderdata_dtor(void *d) {
  HBC::destroy(hbcOf((ScriptObject *)d));
  hbcOf((ScriptObject *)d) = 0;
  return _ZN7avmplus12ScriptObjectD2Ev(d);
}
}

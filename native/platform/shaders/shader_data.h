// The ActionScript objects that belong to a shader, with AIR's layouts: ShaderData, and its properties of the
// classes ShaderInput and ShaderParameter.
#pragma once
#include "program.h"
#include "BuiltinNatives.h"

namespace pixelbender {

using namespace avmplus;

template <class T> T &fieldAt(void *object, int offset) {
  return *(T *)((char *)object + offset);
}

enum ErrorId {
  OUT_OF_MEMORY = 1000,
  INVALID_ARGUMENT = 2004,
  INVALID_BITMAP = 2015,
  WRONG_OUTPUT_TYPE = 2162,
  WRONG_INPUT_CHANNELS = 2163,
  INPUT_MISSING = 2164,
  INPUT_TOO_SHORT = 2165,
  INPUT_WITHOUT_SIZE = 2166,
  TOO_FEW_INPUTS = 2167,
  INPUT_TOO_LARGE = 2177
};

// Classes by their number in AIR's tables
enum BuiltinClass { VECTOR_NUMBER = 14, ERROR = 17, ARGUMENT_ERROR = 28, BYTE_ARRAY = 54 };

enum PlayerClass { SHADER_PARAMETER = 231, SHADER_INPUT = 233, BITMAP_DATA = 304 };

ClassClosure *classOf(Toplevel *toplevel, BuiltinClass number);
ClassClosure *classOf(Toplevel *toplevel, PlayerClass number);
void throwArgumentError(Toplevel *toplevel, ErrorId id, Stringp name = 0);

// Types as the bytecode numbers them
enum Type {
  FLOAT = 1,
  FLOAT2 = 2,
  FLOAT3 = 3,
  FLOAT4 = 4,
  MATRIX2 = 5,
  MATRIX3 = 6,
  MATRIX4 = 7,
  INT = 8,
  INT4 = 11,
  STRING = 12,
  BOOL = 13,
  BOOL4 = 16
};

const char *typeName(int type);  // 0 if there is none
int typeNamed(Stringp name);  // 0 if there is none
int componentsOf(int type);

inline bool isIntegerType(int type) {
  return type >= INT;
}

class ShaderInput {
  ScriptObject *object;

public:
  ShaderInput(ScriptObject *o) : object(o) {}

  ScriptObject *input() { return fieldAt<ScriptObject *>(object, 16); }

  int &width() { return fieldAt<int>(object, 20); }

  int &height() { return fieldAt<int>(object, 24); }

  int &channels() { return fieldAt<int>(object, 28); }

  int &index() { return fieldAt<int>(object, 32); }
};

class ShaderParameter {
  ScriptObject *object;

public:
  ShaderParameter(ScriptObject *o) : object(o) {}

  Stringp type() { return fieldAt<Stringp>(object, 16); }

  void setType(Stringp type) { MMgc::GC::WriteBarrierRC(&fieldAt<Stringp>(object, 16), type); }

  ArrayObject *value() { return fieldAt<ArrayObject *>(object, 20); }

  void setValue(ArrayObject *value) { MMgc::GC::WriteBarrierRC(&fieldAt<ArrayObject *>(object, 20), value); }

  int &mask() { return fieldAt<int>(object, 28); }

  int &firstOp() { return fieldAt<int>(object, 40); }  // of the constants with its value

  int &index() { return fieldAt<int>(object, 44); }
};

class ShaderData {
  ScriptObject *object;

  ScriptObject *member(Stringp name, PlayerClass number);
  void setProperty(ScriptObject *target, Stringp key, Atom value);
  void setName(ScriptObject *target, Stringp name);

public:
  ShaderData(ScriptObject *o) : object(o) {}

  Toplevel *toplevel() { return object->toplevel(); }

  AvmCore *core() { return object->core(); }

  Program *&program() { return fieldAt<Program *>(object, 16); }

  // The properties of one class: for (int i = 0; ScriptObject *member = data.next(i, SHADER_INPUT);)
  ScriptObject *next(int &position, PlayerClass number, Stringp *name = 0);

  // For the loader
  void setKernelName(Stringp name) { setName(object, name); }

  void addMetadata(Stringp key, Atom value);
  void addInput(Stringp name, int index, int channels);
  void addParameter(Stringp name, int mask, int type, int firstOp, int index);
  void addParameterMetadata(Stringp parameter, Stringp key, Stringp value);
  // Without a key, the parameter's value
  void setParameter(Stringp parameter, Stringp key, int type, const Number *values);
};

bool loadBytecode(ShaderData data, ByteArrayObject *bytecode, Program &program);

// What a shader is used for. The player itself supplies the first inputs of a blend mode and a filter
struct Use {
  bool hasOutput;
  int ownInputs;
  bool needsAlpha;
};

void verify(ShaderData data, const Use &use);

}  // namespace pixelbender

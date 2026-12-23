#include "shader_data.h"

using namespace avmplus;

extern "C" {
void *_ZN7avmplus12ScriptObjectD2Ev(void *);
void _ZN7avmplus18PlayerScriptObject13checkNullImplEPvPKc(void *self, void *p, const char *name);
ClassClosure *_ZN7avmplus17ClassManifestBase13lazyInitClassEj(void *manifest, u32 id);
}

namespace pixelbender {

ClassClosure *classOf(Toplevel *toplevel, BuiltinClass number) {
  return _ZN7avmplus17ClassManifestBase13lazyInitClassEj(fieldAt<void *>(toplevel, 36), number);
}

ClassClosure *classOf(Toplevel *toplevel, PlayerClass number) {
  return _ZN7avmplus17ClassManifestBase13lazyInitClassEj(fieldAt<void *>(toplevel, 104), number);
}

void throwArgumentError(Toplevel *toplevel, ErrorId id, Stringp name) {
  classOf(toplevel, ARGUMENT_ERROR)->throwError(id, name);
}

namespace {

const char *const typeNames[BOOL4 + 1] = {0,           "float",     "float2", "float3", "float4", "matrix2x2",
                                          "matrix3x3", "matrix4x4", "int",    "int2",   "int3",   "int4",
                                          0,           "bool",      "bool2",  "bool3",  "bool4"};

}  // namespace

const char *typeName(int type) {
  return type > 0 && type <= BOOL4 ? typeNames[type] : 0;
}

int typeNamed(Stringp name) {
  for (int type = 1; name && type <= BOOL4; type++) {
    if (typeNames[type] && name->equalsLatin1(typeNames[type])) {
      return type;
    }
  }
  return 0;
}

int componentsOf(int type) {
  if (type >= FLOAT && type <= FLOAT4) {
    return type;
  }
  if (type >= MATRIX2 && type <= MATRIX4) {
    int columns = type - MATRIX2 + 2;
    return columns * columns;
  }
  if (type >= INT && type <= INT4) {
    return type - INT + 1;
  }
  if (type >= BOOL && type <= BOOL4) {
    return type - BOOL + 1;
  }
  return 0;
}

ScriptObject *ShaderData::next(int &position, PlayerClass number, Stringp *name) {
  ClassClosure *wanted = classOf(toplevel(), number);
  while ((position = object->nextNameIndex(position))) {
    Atom value = object->nextValue(position);
    if (value == undefinedAtom) {
      return 0;
    }
    if (wanted->isTypeImpl(value)) {
      if (name) {
        *name = core()->string(object->nextName(position));
      }
      return AvmCore::atomToScriptObject(value);
    }
  }
  return 0;
}

// The property of this name, or a new object that is not a property yet
ScriptObject *ShaderData::member(Stringp name, PlayerClass number) {
  Atom key = core()->internString(name)->atom();
  ClassClosure *wanted = classOf(toplevel(), number);
  if (!object->hasAtomProperty(key)) {
    return wanted->constructObject();
  }
  Atom value = object->getAtomProperty(key);
  if (!wanted->isTypeImpl(value)) {
    throwArgumentError(toplevel(), INVALID_ARGUMENT);
  }
  return AvmCore::atomToScriptObject(value);
}

void ShaderData::setProperty(ScriptObject *target, Stringp key, Atom value) {
  target->setAtomProperty(core()->internString(key)->atom(), value);
}

void ShaderData::setName(ScriptObject *target, Stringp name) {
  target->setAtomProperty(core()->internStringLatin1("name")->atom(), core()->internString(name)->atom());
}

void ShaderData::addMetadata(Stringp key, Atom value) {
  if (key) {
    setProperty(object, key, value);
  }
}

void ShaderData::addInput(Stringp name, int index, int channels) {
  if (!name) {
    return;
  }
  ScriptObject *input = member(name, SHADER_INPUT);
  setProperty(object, name, input->atom());
  setName(input, name);
  ShaderInput(input).index() = index;
  ShaderInput(input).channels() = channels;
}

void ShaderData::addParameter(Stringp name, int mask, int type, int firstOp, int index) {
  ScriptObject *target = member(name, SHADER_PARAMETER);
  setName(target, name);
  ShaderParameter parameter(target);
  parameter.mask() = mask;
  parameter.firstOp() = firstOp;
  parameter.index() = index;
  if (typeName(type)) {
    parameter.setType(core()->internStringLatin1(typeName(type)));
  }
  setProperty(object, name, target->atom());
}

void ShaderData::addParameterMetadata(Stringp parameter, Stringp key, Stringp value) {
  if (!parameter) {
    return;
  }
  ScriptObject *target = member(parameter, SHADER_PARAMETER);
  setName(target, parameter);
  if (key && value) {
    setProperty(target, key, value->atom());
  }
}

void ShaderData::setParameter(Stringp parameter, Stringp key, int type, const Number *values) {
  ScriptObject *target = member(parameter, SHADER_PARAMETER);
  int count = componentsOf(type);
  ArrayObject *array = toplevel()->arrayClass()->newArray(count);
  for (int i = 0; i < count; i++) {
    array->setUintProperty(i, isIntegerType(type) ? core()->intToAtom(values[i].i)
                                                  : core()->doubleToAtom(values[i].f));
  }
  if (key) {
    setProperty(target, key, array->atom());
  } else {
    ShaderParameter(target).setValue(array);
  }
}

namespace {

void deleteProgram(ShaderData data) {
  if (data.program()) {
    data.program()->clear();
    free(data.program());
    data.program() = 0;
  }
}

}  // namespace
}  // namespace pixelbender

// The methods of AIR's ShaderDataObject that are stubs in it
extern "C" {
using namespace pixelbender;

void _ZN7avmplus16ShaderDataObject12_setByteCodeEPNS_15ByteArrayObjectE(ScriptObject *object,
                                                                        ByteArrayObject *bytecode) {
  _ZN7avmplus18PlayerScriptObject13checkNullImplEPvPKc(object, bytecode, "byteCode");
  ShaderData data(object);
  deleteProgram(data);
  Program *program = data.program() = (Program *)malloc(sizeof(Program));
  memset(program, 0, sizeof *program);
  if (!loadBytecode(data, bytecode, *program)) {
    program->clear();
    throwArgumentError(data.toplevel(), INVALID_ARGUMENT);
  }
}

void _ZN7avmplus16ShaderDataObject14VerifyForBlendEv(ScriptObject *data) {
  Use blendMode = {true, 2, true};
  verify(data, blendMode);
}

void _ZN7avmplus16ShaderDataObject15VerifyForFilterEv(ScriptObject *data) {
  Use filter = {true, 1, true};
  verify(data, filter);
}

void _ZN7avmplus16ShaderDataObject13VerifyForFillEv(ScriptObject *data) {
  Use fill = {true, 0, false};
  verify(data, fill);
}

void _ZN7avmplus16ShaderDataObject15VerifyForRunnerEb(ScriptObject *data, bool toBitmap) {
  Use job = {toBitmap, 0, false};
  verify(data, job);
}

// ShaderDataObject's destructor calls this in place of ScriptObject's (ir-patches.txt)
void *reflashed_shaderdata_dtor(void *object) {
  deleteProgram((ScriptObject *)object);
  return _ZN7avmplus12ScriptObjectD2Ev(object);
}
}

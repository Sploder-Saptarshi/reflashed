// The checks before a shader is used, and what a run of it needs: the program with the parameters' values in
// it, and copies of the inputs.
#include "shader_data.h"

using namespace avmplus;

extern "C" {
u8 *_ZN7shaders13MemAlignAllocElm(long align, unsigned long size);
void _ZN7shaders12MemAlignFreeEPh(u8 *);
void _ZN12SurfaceImage15VerifyReadWriteEv(void *);
int _ZNK12SurfaceImage5WidthEv(void *);
int _ZNK12SurfaceImage6HeightEv(void *);
bool _ZN6Canvas8LockBitsEPK5SRECTb(void *, const void *, bool);
void _ZN6Canvas10UnlockBitsEb(void *, bool);
u8 *_ZN6Canvas6MemoryEv(void *);
int _ZNK6Canvas5PitchEv(void *);
extern int reflashed_has_shaders;  // rasterizer/bands.c
}

namespace pixelbender {
namespace {

enum InputKind { NO_INPUT, BITMAP, BYTES, NUMBERS };

InputKind kindOf(ScriptObject *input, Toplevel *toplevel) {
  if (!input) {
    return NO_INPUT;
  }
  Atom atom = input->atom();
  return classOf(toplevel, BITMAP_DATA)->isTypeImpl(atom)     ? BITMAP
         : classOf(toplevel, BYTE_ARRAY)->isTypeImpl(atom)    ? BYTES
         : classOf(toplevel, VECTOR_NUMBER)->isTypeImpl(atom) ? NUMBERS
                                                              : NO_INPUT;
}

// AIR scrambles the pointer to the buffer, so that the inline GetLength() of avmplus reads nonsense
u32 lengthOf(ByteArray &bytes) {
  u32 position = bytes.GetPosition();
  bytes.SetPosition(0);
  u32 length = bytes.Available();
  bytes.SetPosition(position);
  return length;
}

u32 numbersIn(ScriptObject *input, InputKind kind) {
  return kind == BYTES ? lengthOf(((ByteArrayObject *)input)->GetByteArray()) / 4
                       : ((DoubleVectorObject *)input)->get_length();
}

void verifySize(ShaderInput input, InputKind kind, Stringp name, Toplevel *toplevel) {
  int width = input.width(), height = input.height(), channels = input.channels();
  if (width < 1 || height < 1) {
    throwArgumentError(toplevel, INPUT_WITHOUT_SIZE, name);
  }
  if (width > 0x2000 || height > 0x2000 || channels > 4) {
    throwArgumentError(toplevel, INPUT_TOO_LARGE, name);
  }
  if (numbersIn(input.input(), kind) < (u32)width * height * channels) {
    throwArgumentError(toplevel, INPUT_TOO_SHORT, name);
  }
}

}  // namespace

void verify(ShaderData data, const Use &use) {
  const Program *program = data.program();
  Toplevel *toplevel = data.toplevel();
  if (!program) {
    return;
  }
  if (!program->ops) {
    throwArgumentError(toplevel, INVALID_ARGUMENT);
  }
  int type = program->outputType();
  if (use.hasOutput && type != FLOAT4 && (use.needsAlpha || type != FLOAT3)) {
    throwArgumentError(toplevel, WRONG_OUTPUT_TYPE);
  }

  int found = 0;
  Stringp name;
  for (int i = 0; ScriptObject *member = data.next(i, SHADER_INPUT, &name); found++) {
    ShaderInput input(member);
    if (use.ownInputs && input.index() < use.ownInputs) {
      if (input.channels() != 4 && (use.needsAlpha || input.channels() != 3)) {
        throwArgumentError(toplevel, WRONG_INPUT_CHANNELS, name);
      }
      continue;
    }
    InputKind kind = kindOf(input.input(), toplevel);
    if (kind == NO_INPUT) {
      throwArgumentError(toplevel, INPUT_MISSING, name);
    }
    if (kind != BITMAP) {
      verifySize(input, kind, name, toplevel);
    }
  }
  if (found < use.ownInputs || found < program->textures()) {
    throwArgumentError(toplevel, TOO_FEW_INPUTS);
  }
  if (found > 16) {
    throwArgumentError(toplevel, INVALID_ARGUMENT);
  }
}

namespace {

// The layouts of Texture, TextureSet and Instance are AIR's
struct Texture {
  enum Format { PIXELS = 0, FLOATS = 2 };

  short width, height;
  int info;  // bytes in a row << 8 | channels << 4 | format
  u8 *data;

  int pitch() const { return info >> 8; }

  // False if there is no memory for it
  bool allocate(int width_, int height_, int pitch, int channels, Format format) {
    unsigned long long size = (unsigned long long)pitch * height_ + 4;
    data = size >> 31 ? 0 : _ZN7shaders13MemAlignAllocElm(16, (unsigned long)size);
    width = width_;
    height = height_;
    info = pitch << 8 | (channels & 15) << 4 | format;
    return data != 0;
  }
};

struct TextureSet {
  enum { COUNT = 16 };

  Texture textures[COUNT];

  static TextureSet *create() {
    TextureSet *set = (TextureSet *)malloc(sizeof(TextureSet));
    memset(set, 0, sizeof *set);
    return set;
  }

  static void destroy(TextureSet *set) {
    for (int i = 0; set && i < COUNT; i++) {
      if (set->textures[i].data) {
        _ZN7shaders12MemAlignFreeEPh(set->textures[i].data);
      }
    }
    free(set);
  }

  TextureSet *copy() const {
    TextureSet *set = create();
    for (int i = 0; i < COUNT; i++) {
      const Texture &from = textures[i];
      Texture &to = set->textures[i];
      to = from;
      if (from.data && to.allocate(from.width, from.height, from.pitch(), from.info >> 4,
                                   Texture::Format(from.info & 15))) {
        memcpy(to.data, from.data, from.pitch() * from.height);
      }
    }
    return set;
  }
};

// AIR's VanillaRC::RCPtr counts the references and calls the second of the virtual functions after the last
// one
struct Instance {
  typedef void (*Destructor)(Instance *);

  const Destructor *virtualFunctions;
  int references;
  int count;
  Op *ops;
  TextureSet *textures;

  static Instance *create(const Op *ops, int count, TextureSet *textures);
};

void destroyInstance(Instance *instance) {
  free(instance->ops);
  TextureSet::destroy(instance->textures);
  instance->ops = 0;
  instance->textures = 0;
}

void deleteInstance(Instance *instance) {
  destroyInstance(instance);
  free(instance);
}

Instance *Instance::create(const Op *ops, int count, TextureSet *textures) {
#ifdef REFLASHED_THREADS
  reflashed_has_shaders = 1;
#endif
  static const Destructor destructors[] = {destroyInstance, deleteInstance};
  Instance *instance = (Instance *)malloc(sizeof(Instance));
  instance->virtualFunctions = destructors;
  instance->references = 0;
  instance->count = count;
  instance->ops = (Op *)malloc(count * sizeof(Op));
  memcpy(instance->ops, ops, count * sizeof(Op));
  instance->textures = textures;
  return instance;
}

void setParameters(ShaderData data, Program &program) {
  for (int i = 0; ScriptObject *member = data.next(i, SHADER_PARAMETER);) {
    ShaderParameter parameter(member);
    int type = typeNamed(parameter.type());
    u32 count = componentsOf(type), first = parameter.firstOp();
    if (first + count > program.count) {
      return;
    }
    ArrayObject *values = parameter.value();
    for (u32 k = 0; k < count; k++) {
      Op &op = program.ops[first + k];
      if (op.opcode != CONSTANT) {
        continue;
      }
      op.value.i = 0;
      if (!values || !values->hasUintProperty(k)) {
        continue;
      }
      Atom value = values->getUintProperty(k);
      if (!AvmCore::isNumber(value)) {
        throwArgumentError(data.toplevel(), INVALID_ARGUMENT);
      }
      if (isIntegerType(type)) {
        op.value.i = AvmCore::integer(value);
      } else {
        op.value.f = (float)AvmCore::number(value);
      }
    }
  }
}

// These two return 0 or the error to throw

int copyBitmap(ScriptObject *bitmapData, Texture &texture) {
  void *image = fieldAt<void *>(bitmapData, 40);
  if (image) {
    _ZN12SurfaceImage15VerifyReadWriteEv(image);
  }
  void *canvas = image ? fieldAt<void *>(image, 256) : 0;
  if (!canvas || !_ZNK6Canvas5PitchEv(canvas)) {
    return INVALID_BITMAP;
  }
  _ZN6Canvas8LockBitsEPK5SRECTb(canvas, 0, false);
  int width = _ZNK12SurfaceImage5WidthEv(image), height = _ZNK12SurfaceImage6HeightEv(image);
  int pitch = abs(_ZNK6Canvas5PitchEv(canvas));
  const u8 *pixels = _ZN6Canvas6MemoryEv(canvas);
  bool copied = pixels && texture.allocate(width, height, pitch, 4, Texture::PIXELS);
  if (copied) {
    // Canvas::Inverted: whether the last row comes first
    bool inverted = (*(bool (***)(void *))canvas)[6](canvas);
    for (int y = 0; y < height; y++) {
      memcpy(texture.data + y * pitch, pixels + (inverted ? height - 1 - y : y) * pitch, pitch);
    }
  }
  _ZN6Canvas10UnlockBitsEb(canvas, false);
  return copied ? 0 : OUT_OF_MEMORY;
}

int copyNumbers(ShaderInput input, InputKind kind, Texture &texture) {
  int perRow = input.width() * input.channels();
  if (!texture.allocate(input.width(), input.height(), (perRow * 4 + 15) & ~15, input.channels(),
                        Texture::FLOATS)) {
    return OUT_OF_MEMORY;
  }
  ByteArray *bytes = kind == BYTES ? &((ByteArrayObject *)input.input())->GetByteArray() : 0;
  if (bytes) {
    bytes->SetPosition(0);
  }
  u32 next = 0;
  for (int y = 0; y < input.height(); y++) {
    float *row = (float *)(texture.data + y * texture.pitch());
    for (int x = 0; x < perRow; x++) {
      row[x] = bytes ? bytes->ReadFloat()
                     : (float)((DoubleVectorObject *)input.input())->getUintPropertyFast(next++);
    }
  }
  return 0;
}

TextureSet *copyInputs(ShaderData data) {
  Toplevel *toplevel = data.toplevel();
  TextureSet *set = TextureSet::create();
  for (int i = 0; ScriptObject *member = data.next(i, SHADER_INPUT);) {
    ShaderInput input(member);
    if ((u32)input.index() >= TextureSet::COUNT - 1) {
      break;
    }
    Texture &texture = set->textures[input.index() + 1];
    InputKind kind = kindOf(input.input(), toplevel);
    if (texture.data || kind == NO_INPUT) {
      continue;
    }
    int error = kind == BITMAP ? copyBitmap(input.input(), texture) : copyNumbers(input, kind, texture);
    if (error) {
      TextureSet::destroy(set);
      ClassClosure *errorClass = error == OUT_OF_MEMORY ? classOf(toplevel, ERROR)
                                                        : classOf(toplevel, ARGUMENT_ERROR);
      errorClass->throwError(error);
    }
  }
  return set;
}

}  // namespace
}  // namespace pixelbender

extern "C" {
using namespace pixelbender;

// ShaderDataObject::CreateRenderInstance
void *_ZN7avmplus16ShaderDataObject20CreateRenderInstanceEbb(ScriptObject *object, bool, bool precise) {
  ShaderData data(object);
  Program *program = data.program();
  if (!program || !program->ops) {
    return 0;
  }
  setParameters(data, *program);
  TextureSet *textures = copyInputs(data);
  Instance *instance = Instance::create(program->ops, program->count, textures);
  instance->ops[0].flag = precise;
  return instance;
}

// ShaderRenderInstance::Duplicate
void *_ZN7avmplus20ShaderRenderInstance9DuplicateEv(Instance *instance) {
  return Instance::create(instance->ops, instance->count, instance->textures->copy());
}
}

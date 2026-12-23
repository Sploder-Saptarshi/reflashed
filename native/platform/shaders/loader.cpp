// Pixel Bender bytecode to a program for ssmir. AIR for iOS has the interpreter without this loader; what it
// accepts and refuses is Flash Player's.
//
// An instruction has 8 bytes: the opcode, the register it writes (16 bits), the mask of the components it
// writes, the size of a matrix (its columns less one, or 0), the size of the operand, the register it reads,
// and its swizzle, which says for each component written which one is read. The first operand is also the
// target, as in `to += from`.
#include "shader_data.h"

namespace pixelbender {
namespace {

enum Instruction {
  I_NOP = 0,
  I_ADD = 1,
  I_DIV = 4 + 1,
  I_MATRIX_LAST = 4,  // add, subtract, multiply and reciprocal work on matrices too
  I_MOV = 0x1d,
  I_FLOAT_TO_INT = 0x1e,
  I_INT_TO_FLOAT = 0x1f,
  I_MATRIX_MATRIX = 0x20,
  I_VECTOR_MATRIX = 0x21,
  I_MATRIX_VECTOR = 0x22,
  I_NORMALIZE = 0x23,
  I_LENGTH = 0x24,
  I_DISTANCE = 0x25,
  I_DOT = 0x26,
  I_CROSS = 0x27,
  I_EQUAL = 0x28,
  I_NOT_EQUAL = 0x29,
  I_LESS = 0x2a,
  I_LESS_EQUAL = 0x2b,
  I_NOT = 0x2c,
  I_AND = 0x2d,
  I_OR = 0x2e,
  I_XOR = 0x2f,
  I_SAMPLE_NEAREST = 0x30,
  I_SAMPLE_LINEAR = 0x31,
  I_CONSTANT = 0x32,
  I_SELECT = 0x33,
  I_IF = 0x34,
  I_ELSE = 0x35,
  I_END_IF = 0x36,
  I_FLOAT_TO_BOOL = 0x37,
  I_BOOL_TO_FLOAT = 0x38,
  I_INT_TO_BOOL = 0x39,
  I_BITS_TO_FLOAT = 0x3a,
  I_VECTOR_EQUAL = 0x3b,
  I_VECTOR_NOT_EQUAL = 0x3c,
  I_ANY = 0x3d,
  I_ALL = 0x3e,
  I_METADATA = 0xa0,
  I_PARAMETER = 0xa1,
  I_PARAMETER_METADATA = 0xa2,
  I_INPUT = 0xa3,
  I_KERNEL_NAME = 0xa4,
  I_VERSION = 0xa5
};

// ssmir's opcode for the instructions up to I_INT_TO_FLOAT
const u8 floatOpcodes[I_INT_TO_FLOAT + 1] = {
    MOV, ADD,  SUB,   MUL,  RECIPROCAL, DIV,  ATAN2,        POW,         MOD, MIN,  MAX,  STEP,
    SIN, COS,  TAN,   ASIN, ACOS,       ATAN, EXP,          EXP2,        LOG, LOG2, SQRT, RECIPROCAL_SQRT,
    ABS, SIGN, FLOOR, CEIL, FRACT,      MOV,  FLOAT_TO_INT, INT_TO_FLOAT};

// The compares write their results here: the first register for integers
enum { RESULT = 0x8000 * 4 };

int temporary(int register_, int component = 0) {
  return TEMPORARIES + register_ * 4 + component;
}

u32 swapBytes(u32 v) {
  return (v >> 8 & 0xff) | (v & 0xff) << 8;
}

int countComponents(u32 mask) {
  return (mask & 1) + (mask >> 1 & 1) + (mask >> 2 & 1) + (mask >> 3 & 1);
}

// The i-th component in a mask, or the first of all if it has fewer
int componentInMask(int i, u32 mask) {
  for (int component = 0; component < 4; component++) {
    if (mask & (8 >> component) && i-- == 0) {
      return component;
    }
  }
  return 0;
}

struct Source {
  u32 number;
  u32 swizzle;

  Source() {}

  Source(u32 word) : number(swapBytes(word >> 16)), swizzle(word >> 8 & 0xff) {}

  bool isInteger() const { return number >= 0x8000; }

  int component(int i) const { return number * 4 + (swizzle >> ((6 - 2 * i) & 31) & 3); }
};

struct Target {
  u32 number;
  u32 mask;

  Target() {}

  Target(u32 number_, u32 mask_) : number(number_), mask(mask_) {}

  bool isInteger() const { return number >= 0x8000; }

  int first() const { return number * 4; }

  int component(int i) const { return first() + componentInMask(i, mask); }

  int components() const { return countComponents(mask); }
};

// A matrix2x2 is in one register, a larger one has a register for each column
struct Matrix {
  int first;
  int columns;

  Matrix(int first_, int columns_) : first(first_), columns(columns_) {}

  int at(int column, int row) const { return first + column * (columns == 2 ? 2 : 4) + row; }
};

class IfStack {
  enum { LIMIT = 4096 };

  u8 hasElse[LIMIT];

public:
  int depth;
  int deepest;

  IfStack() : depth(0), deepest(0) {}

  bool open() {
    if (depth == LIMIT) {
      return false;
    }
    hasElse[depth++] = false;
    if (depth > deepest) {
      deepest = depth;
    }
    return true;
  }

  bool otherwise() {
    if (depth == 0 || hasElse[depth - 1]) {
      return false;
    }
    hasElse[depth - 1] = true;
    return true;
  }

  bool close() { return depth-- > 0; }
};

// The functions that return a bool return false if the bytecode is invalid
class Loader {
  ShaderData data;
  ByteArrayObject *bytecode;
  Program &program;

  // The instruction being read
  u8 opcode;
  Target to;
  Source from;
  u32 secondWord;
  int columns;  // of a matrix, else 0
  int size;

  // What has been seen so far
  int constants;
  int textures;
  int parameters;
  Stringp parameter;  // the one that metadata belongs to, and the first of its constants
  u32 parameterOp;
  Target output;
  int outputType;
  IfStack ifs;
  u32 firstIf;

public:
  Loader(ShaderData data_, ByteArrayObject *bytecode_, Program &program_)
      : data(data_), bytecode(bytecode_), program(program_), constants(0), textures(0), parameters(0),
        parameter(0), parameterOp(0), outputType(0), firstIf(0) {}

  bool load() {
    bytes().SetEndian(kBigEndian);
    bytes().SetPosition(0);
    program.add(START);
    while (bytes().Available()) {
      readInstruction();
      if (!checkSize() || !translate()) {
        return false;
      }
    }
    return finish();
  }

private:
  // Reading. ByteArray throws the EOFError when it ends too soon

  ByteArray &bytes() { return bytecode->GetByteArray(); }

  u32 readWord() { return bytes().ReadU32(); }

  int readByte() { return bytes().ReadU8(); }

  int readShort() { return swapBytes(bytes().ReadU16()); }

  // 0 if it does not end
  Stringp readString() {
    u32 start = bytes().GetPosition();
    do {
      if (!bytes().Available()) {
        return 0;
      }
    } while (readByte());
    u32 length = bytes().GetPosition() - start;
    bytes().SetPosition(start);
    return bytecode->readUTFBytes(length);
  }

  void readInstruction() {
    u32 word = readWord();
    secondWord = readWord();
    opcode = word >> 24;
    to = Target(swapBytes(word >> 8), word >> 4 & 15);
    from = Source(secondWord);
    columns = word >> 2 & 3 ? (word >> 2 & 3) + 1 : 0;
    size = (word & 3) + 1;
  }

  // Declarations are not in units of 8 bytes: what follows the opcode is read again
  void rereadOperands() { bytes().SetPosition(bytes().GetPosition() - 7); }

  // Writing

  // to = opcode(to, from), as almost all of ssmir's operations are
  void emit(int opcode_, int to_, int from_) { program.add((Opcode)opcode_, to_, from_, to_); }

  bool floatsOnly() const { return !to.isInteger() && !from.isInteger(); }

  bool integersOnly() const { return to.isInteger() && from.isInteger(); }

  Matrix targetMatrix() const { return Matrix(to.first(), columns); }

  Matrix sourceMatrix() const { return Matrix(from.number * 4, columns); }

  // Translating

  bool checkSize() const {
    if (opcode > I_SELECT) {
      return true;
    }
    if (columns) {
      return floatsOnly();
    }
    switch (opcode) {
    case I_CONSTANT: return constants <= 0x20000;
    case I_LENGTH: return to.components() == 1;
    case I_SAMPLE_NEAREST:
    case I_SAMPLE_LINEAR: return size == 2;
    case I_SELECT: return size == 1;
    default: return to.components() == size;
    }
  }

  bool translate() {
    switch (opcode) {
    case I_NOP: return true;
    case I_VECTOR_MATRIX:
    case I_MATRIX_VECTOR: return vectorAndMatrix();
    case I_NORMALIZE: return normalize();
    case I_LENGTH: return length();
    case I_DISTANCE: return distance();
    case I_DOT: return dot();
    case I_CROSS: return cross();
    case I_EQUAL:
    case I_NOT_EQUAL: return columns ? compareMatrices() : compareVectors();
    case I_LESS:
    case I_LESS_EQUAL:
    case I_VECTOR_EQUAL:
    case I_VECTOR_NOT_EQUAL: return compareComponents();
    case I_NOT:
    case I_AND:
    case I_OR:
    case I_XOR: return logic();
    case I_SAMPLE_NEAREST:
    case I_SAMPLE_LINEAR: return sample();
    case I_CONSTANT: return constant();
    case I_SELECT: return select();
    case I_IF: return beginIf();
    case I_ELSE: program.add(ELSE); return ifs.otherwise();
    case I_END_IF: program.add(END_IF); return ifs.close();
    case I_BOOL_TO_FLOAT:
    case I_BITS_TO_FLOAT: return bitsToFloat();
    case I_ANY:
    case I_ALL: return anyOrAll();
    case I_METADATA: return metadata();
    case I_PARAMETER: return declareParameter();
    case I_PARAMETER_METADATA: return parameterMetadata();
    case I_INPUT: return declareInput();
    case I_KERNEL_NAME: return kernelName();
    case I_VERSION: return version();
    default:
      if (opcode > I_MATRIX_MATRIX && opcode != I_FLOAT_TO_BOOL && opcode != I_INT_TO_BOOL) {
        return false;
      }
      return columns ? matrixArithmetic() : arithmetic();
    }
  }

  bool arithmetic() {
    bool integers = to.isInteger() && opcode >= I_ADD && opcode <= I_DIV && opcode != 4;
    bool toInteger = integers || opcode == I_FLOAT_TO_INT || opcode == I_FLOAT_TO_BOOL ||
                     opcode == I_INT_TO_BOOL;
    bool fromInteger = integers || opcode == I_INT_TO_FLOAT || opcode == I_INT_TO_BOOL;
    if (opcode == I_MOV ? to.isInteger() != from.isInteger()
                        : to.isInteger() != toInteger || from.isInteger() != fromInteger) {
      return false;
    }
    int operation = opcode > I_INT_TO_FLOAT ? MOV : floatOpcodes[opcode];
    if (integers) {
      operation = opcode == I_DIV ? INT_DIV : INT_ADD + opcode - I_ADD;
    }
    for (int i = 0; i < to.components(); i++) {
      emit(operation, to.component(i), from.component(i));
    }
    return true;
  }

  bool matrixArithmetic() {
    if (to.mask) {
      return false;
    }
    if (opcode == I_MATRIX_MATRIX) {
      multiplyMatrices();
      return true;
    }
    if (opcode > I_MATRIX_LAST && opcode != I_MOV) {
      return false;
    }
    for (int column = 0; column < columns; column++) {
      for (int row = 0; row < columns; row++) {
        emit(floatOpcodes[opcode], targetMatrix().at(column, row), sourceMatrix().at(column, row));
      }
    }
    return true;
  }

  void multiplyMatrices() {
    Matrix target = targetMatrix(), source = sourceMatrix(), product(TEMPORARIES, columns);
    for (int column = 0; column < columns; column++) {
      for (int row = 0; row < columns; row++) {
        int sum = product.at(column, row);
        for (int k = 0; k < columns; k++) {
          // the element after the sum is free: it is computed next, or is a temporary beyond the matrix
          int term = k ? sum + 1 : sum;
          emit(MOV, term, source.at(column, k));
          emit(MUL, term, target.at(k, row));
          if (k) {
            emit(ADD, sum, term);
          }
        }
      }
    }
    for (int column = 0; column < columns; column++) {
      for (int row = 0; row < columns; row++) {
        emit(MOV, target.at(column, row), product.at(column, row));
      }
    }
  }

  bool vectorAndMatrix() {
    if (!columns) {
      return to.components() == 1;
    }
    if (to.components() != columns) {
      return false;
    }
    Matrix matrix = sourceMatrix();
    for (int i = 0; i < columns; i++) {
      for (int k = 0; k < columns; k++) {
        int element = opcode == I_MATRIX_VECTOR ? matrix.at(k, i) : matrix.at(i, k);
        // the order of the factors is Flash's: it decides which NaN comes out
        emit(MOV, temporary(0, i + k), columns == 2 ? to.component(k) : element);
        emit(MUL, temporary(0, i + k), columns == 2 ? element : to.component(k));
      }
      for (int k = 1; k < columns; k++) {
        emit(ADD, temporary(0, i), temporary(0, i + k));
      }
    }
    for (int i = 0; i < columns; i++) {
      emit(MOV, to.component(i), temporary(0, i));
    }
    return true;
  }

  // sum = from.x² + from.y² + ...
  void sumOfSquares(int sum, int term) {
    emit(MOV, sum, from.component(0));
    emit(MUL, sum, from.component(0));
    for (int i = 1; i < size; i++) {
      emit(MOV, term, from.component(i));
      emit(MUL, term, from.component(i));
      emit(ADD, sum, term);
    }
  }

  bool normalize() {
    if (!floatsOnly() || size == 1) {
      return false;
    }
    sumOfSquares(temporary(0), temporary(0, 1));
    emit(RECIPROCAL_SQRT, temporary(0), temporary(0));
    for (int i = 0; i < size; i++) {
      emit(MOV, to.component(i), from.component(i));
      emit(MUL, to.component(i), temporary(0));
    }
    return true;
  }

  bool length() {
    if (columns || !floatsOnly() || size == 1) {
      return false;
    }
    sumOfSquares(to.component(0), temporary(0));
    emit(SQRT, to.component(0), to.component(0));
    return true;
  }

  bool distance() {
    if (columns || !floatsOnly() || size == 1) {
      return false;
    }
    int sum = to.component(0);
    emit(SUB, sum, from.component(0));
    emit(MUL, sum, sum);
    for (int i = 1; i < size; i++) {
      emit(MOV, temporary(0), to.component(i));
      emit(SUB, temporary(0), from.component(i));
      emit(MUL, temporary(0), temporary(0));
      emit(ADD, sum, temporary(0));
    }
    emit(SQRT, sum, sum);
    return true;
  }

  bool dot() {
    if (columns || !floatsOnly()) {
      return false;
    }
    int sum = to.component(0);
    emit(MUL, sum, from.component(0));
    for (int i = 1; i < size; i++) {
      emit(MOV, temporary(0), to.component(i));
      emit(MUL, temporary(0), from.component(i));
      emit(ADD, sum, temporary(0));
    }
    return true;
  }

  bool cross() {
    if (columns || !floatsOnly() || size != 3) {
      return false;
    }
    for (int i = 0; i < 3; i++) {
      int next = (i + 1) % 3, last = (i + 2) % 3;
      emit(MOV, temporary(i), to.component(next));
      emit(MUL, temporary(i), from.component(last));
      emit(MOV, temporary(i + 1), to.component(last));
      emit(MUL, temporary(i + 1), from.component(next));
      emit(SUB, temporary(i), temporary(i + 1));
    }
    for (int i = 0; i < 3; i++) {
      emit(MOV, to.component(i), temporary(i));
    }
    return true;
  }

  // Whether all components are equal, or any is not
  bool compareVectors() {
    if (to.isInteger() != from.isInteger()) {
      return false;
    }
    bool equal = opcode == I_EQUAL;
    int compare = from.isInteger() ? (equal ? INT_EQUAL : INT_NOT_EQUAL)
                                   : (equal ? FLOAT_EQUAL : FLOAT_NOT_EQUAL);
    for (int i = 0; i < to.components(); i++) {
      emit(MOV, temporary(0), to.component(i));
      // Flash's bug: it compares with the first component of the source each time
      emit(compare, temporary(0), from.component(0));
      emit(i == 0 ? MOV : equal ? AND : OR, RESULT, temporary(0));
    }
    return true;
  }

  bool compareMatrices() {
    if (opcode == I_NOT_EQUAL) {
      // Flash's bug: it never stores a result
      return true;
    }
    for (int column = 0; column < columns; column++) {
      for (int row = 0; row < columns; row++) {
        emit(MOV, temporary(0), targetMatrix().at(column, row));
        emit(FLOAT_EQUAL, temporary(0), sourceMatrix().at(column, row));
        emit(column || row ? AND : MOV, RESULT, temporary(0));
      }
    }
    return true;
  }

  Opcode componentCompare() const {
    bool integers = from.isInteger();
    switch (opcode) {
    case I_LESS: return integers ? INT_LESS : FLOAT_LESS;
    case I_LESS_EQUAL: return integers ? INT_LESS_EQUAL : FLOAT_LESS_EQUAL;
    case I_VECTOR_EQUAL: return integers ? INT_EQUAL : FLOAT_EQUAL;
    default: return integers ? INT_NOT_EQUAL : FLOAT_NOT_EQUAL;
    }
  }

  bool compareComponents() {
    if (columns || to.isInteger() != from.isInteger()) {
      return false;
    }
    for (int i = 0; i < to.components(); i++) {
      emit(MOV, RESULT + i, to.component(i));
      emit(componentCompare(), RESULT + i, from.component(i));
    }
    return true;
  }

  bool logic() {
    if (columns || !integersOnly() || size != 1) {
      return false;
    }
    static const u8 opcodes[] = {NOT, AND, OR, XOR};
    emit(opcodes[opcode - I_NOT], to.component(0), from.component(0));
    return true;
  }

  bool bitsToFloat() {
    if (!from.isInteger() || to.isInteger()) {
      return false;
    }
    for (int i = 0; i < to.components(); i++) {
      emit(XOR, to.component(i), to.component(i));
      emit(opcode == I_BITS_TO_FLOAT ? INT_NOT_EQUAL : FLOAT_NOT_EQUAL, to.component(i), from.component(i));
    }
    return true;
  }

  bool anyOrAll() {
    if (!integersOnly()) {
      return false;
    }
    emit(MOV, to.component(0), from.component(0));
    for (int i = 1; i < to.components(); i++) {
      emit(opcode == I_ANY ? OR : CLEAR_IF_ZERO, to.component(0), from.component(i));
    }
    return true;
  }

  bool sample() {
    if (to.isInteger()) {
      return false;
    }
    int texture = (secondWord & 0xff) + 1;
    Op *op = program.add(SAMPLE, to.first(), from.component(0), from.component(1));
    op->texture = texture;
    op->mask = to.mask;
    op->flag = opcode == I_SAMPLE_LINEAR;
    if (texture > textures) {
      textures = texture;
    }
    return true;
  }

  bool constant() {
    Number value;
    value.i = to.isInteger() ? from.number : secondWord;
    int source = constantRegister(value);
    for (int component = 0; component < 4; component++) {
      if (to.mask & (8 >> component)) {
        emit(MOV, to.first() + component, source);
      }
    }
    return true;
  }

  int constantRegister(Number value) {
    for (u32 i = 0; i < program.count; i++) {
      const Op &op = program.ops[i];
      if (op.opcode == CONSTANT && !op.a &&
          (to.isInteger() ? op.value.i == value.i : op.value.f == value.f)) {
        return op.to;
      }
    }
    Op *op = program.add(CONSTANT, CONSTANTS + constants++ * 4);
    op->value = value;
    return op->to;
  }

  void emitSelect(int to_, int condition, int then, int otherwise) {
    program.add(SELECT, to_, condition, then)->value.i = otherwise;
  }

  bool select() {
    u32 thenWord = readWord(), elseWord = readWord();
    Source then(thenWord), otherwise(elseWord);
    int count = (thenWord >> 6 & 3) + 1;
    if (!from.isInteger() || count != int(elseWord >> 6 & 3) + 1) {
      return false;
    }
    if (columns) {
      return selectMatrix(then, otherwise);
    }
    if (then.isInteger() != otherwise.isInteger() || then.isInteger() != to.isInteger()) {
      return false;
    }
    // the condition is one component, and stands for the others where the swizzle leaves them 0
    u32 condition = from.swizzle >> 6;
    from.swizzle |= condition << 4 | condition << 2 | condition;
    for (int i = 0; i < count; i++) {
      emitSelect(to.component(i), from.component(i), then.component(i), otherwise.component(i));
    }
    return true;
  }

  bool selectMatrix(const Source &then, const Source &otherwise) {
    if (!then.isInteger() || !otherwise.isInteger()) {
      return false;
    }
    Matrix thenMatrix(then.number * 4, columns), elseMatrix(otherwise.number * 4, columns);
    for (int column = 0; column < columns; column++) {
      for (int row = 0; row < columns; row++) {
        // there are only four components: an index beyond them reads as the first
        int i = columns == 3 ? column : column * columns + row;
        emitSelect(i < 4 ? to.component(i) : to.first(), i < 4 ? from.component(i) : from.number * 4,
                   thenMatrix.at(column, row), elseMatrix.at(column, row));
      }
    }
    return true;
  }

  bool beginIf() {
    if (!from.isInteger() || !ifs.open()) {
      return false;
    }
    if (!firstIf) {
      firstIf = program.count;
    }
    program.add(IF, from.component(0));
    return true;
  }

  // Declarations

  void readValues(int type, Number *values) {
    for (int i = 0; i < componentsOf(type); i++) {
      if (isIntegerType(type)) {
        values[i].i = readShort();
      } else {
        values[i].f = bytes().ReadFloat();
      }
    }
  }

  bool metadata() {
    rereadOperands();
    int type = readByte();
    Stringp key = readString();
    if (type == STRING) {
      Stringp value = readString();
      data.addMetadata(key, value ? value->atom() : data.core()->intToAtom(0));
      return true;
    }
    if (type != INT) {
      return false;
    }
    data.addMetadata(key, data.core()->intToAtom(readShort()));
    return true;
  }

  bool parameterMetadata() {
    rereadOperands();
    int type = readByte();
    Stringp key = readString();
    if (type == STRING) {
      data.addParameterMetadata(parameter, key, readString());
      return true;
    }
    Number values[16];
    int count = componentsOf(type);
    readValues(type, values);
    if (!parameter || !count) {
      return true;
    }
    if (key && key->equalsLatin1("defaultValue")) {
      data.setParameter(parameter, 0, type, values);
      for (int i = 0; i < count && parameterOp + i < program.count; i++) {
        program.ops[parameterOp + i].value = values[i];
      }
    }
    data.setParameter(parameter, key, type, values);
    return true;
  }

  bool declareParameter() {
    enum { IN = 1, OUT = 2 };

    rereadOperands();
    int qualifier = readByte(), type = readByte();
    if (type == STRING) {
      return false;
    }
    u32 number = readShort();
    Target target(number, readByte() & 15);
    Stringp name = readString();
    if (!name) {
      return true;
    }
    parameter = name;
    if (name->equalsLatin1("_OutCoord")) {
      return qualifier == IN && type == FLOAT2 && declareCoordinates(target);
    }
    if (qualifier == OUT) {
      output = target;
      outputType = type;
      return true;
    }
    data.addParameter(name, target.mask, type, program.count, parameters++);
    parameterOp = program.count;
    addParameterConstants(type, target);
    return true;
  }

  bool declareCoordinates(const Target &target) {
    static const Opcode opcodes[] = {COORDINATE_X, COORDINATE_Y};
    for (int i = 0; i < 2 && i < target.components(); i++) {
      program.add(opcodes[i], target.component(i));
    }
    return true;
  }

  // Constants that get the parameter's values before each run
  void addParameterConstants(int type, const Target &target) {
    int columns_ = type >= MATRIX2 && type <= MATRIX4 ? type - MATRIX2 + 2 : 0;
    Matrix matrix(target.first(), columns_);
    for (int i = 0; i < componentsOf(type); i++) {
      program.add(CONSTANT, columns_ ? matrix.at(i / columns_, i % columns_) : target.component(i), 1);
    }
  }

  bool declareInput() {
    rereadOperands();
    int index = readByte(), channels = readByte();
    data.addInput(readString(), index, channels);
    return true;
  }

  bool kernelName() {
    rereadOperands();
    if (Stringp name = bytecode->readUTFBytes(readShort())) {
      data.setKernelName(name);
    }
    return true;
  }

  bool version() {
    rereadOperands();
    int low = readShort(), high = readShort();
    return low == 1 && high == 0;
  }

  bool finish() {
    if (ifs.depth > 0 || outputType < FLOAT || outputType > FLOAT4) {
      return false;
    }
    program.add(OUTPUT, output.first())->mask = output.mask;
    program.add(END);
    for (u32 i = 0; i < program.count; i++) {
      if (program.ops[i].opcode == CONSTANT) {
        program.ops[i].a = 0;
      }
    }
    if (firstIf) {
      program.ops[firstIf].a = ifs.deepest;
    }
    Op &start = program.ops[0];
    start.to = program.count;
    start.a = outputType;
    start.b = program.renumberRegisters();
    start.value.i = textures;
    return true;
  }
};

}  // namespace

bool loadBytecode(ShaderData data, ByteArrayObject *bytecode, Program &program) {
  return Loader(data, bytecode, program).load();
}

}  // namespace pixelbender

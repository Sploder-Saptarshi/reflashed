// Compiles the ActionScript 1 and 2 of our test movies to byte code (AVM1): the part of the language that is
// JavaScript's syntax too, so that acorn can parse it. What is not supported throws.
//
// These functions of the timeline become actions, as in Flash: trace(value), stop(), gotoAndStop(frame), set(variable,
// value), loadVariables(url, target), loadMovieNum(url, level).

import {
  parse,
  type Expression,
  type Function as FunctionNode,
  type Identifier,
  type MemberExpression,
  type Node,
  type Statement,
} from 'acorn';
import { Bytes } from './bytes';

const op = {
  subtract: 0x0b,
  multiply: 0x0c,
  divide: 0x0d,
  not: 0x12,
  pop: 0x17,
  getVariable: 0x1c,
  setVariable: 0x1d,
  trace: 0x26,
  defineLocal: 0x3c,
  callFunction: 0x3d,
  return: 0x3e,
  newObject: 0x40,
  declareLocal: 0x41,
  initArray: 0x42,
  initObject: 0x43,
  add: 0x47,
  less: 0x48,
  equals: 0x49,
  duplicate: 0x4c,
  getMember: 0x4e,
  setMember: 0x4f,
  callMethod: 0x52,
  newMethod: 0x53,
  greater: 0x67,
  stop: 0x07,
  // those with operands
  gotoFrame: 0x81,
  loadLevel: 0x83,
  push: 0x96,
  jump: 0x99,
  getUrl: 0x9a,
  defineFunction: 0x9b,
  if: 0x9d,
} as const;

type Value = string | number | boolean | null | undefined;

const BINARY: Record<string, number[]> = {
  '+': [op.add],
  '-': [op.subtract],
  '*': [op.multiply],
  '/': [op.divide],
  '<': [op.less],
  '>': [op.greater],
  '==': [op.equals],
  '!=': [op.equals, op.not],
  '<=': [op.greater, op.not],
  '>=': [op.less, op.not],
};

/** Byte code; values pushed one after the other share an action. */
class Code {
  private readonly bytes = new Bytes();
  private readonly pushes = new Bytes();

  push(value: Value): this {
    const { pushes } = this;
    switch (typeof value) {
      case 'string':
        pushes.u8(0).string(value);
        break;
      case 'boolean':
        pushes.u8(5, value ? 1 : 0);
        break;
      case 'number':
        if (Number.isInteger(value) && value === (value | 0)) {
          pushes.u8(7).u32(value);
        } else {
          // the two halves of a double are the other way round
          const [low, high] = new Uint32Array(new Float64Array([value]).buffer);
          pushes.u8(6).u32(high, low);
        }

        break;
      default:
        pushes.u8(value === null ? 2 : 3);
    }

    return this;
  }

  do(...codes: number[]): this {
    this.endPush();
    this.bytes.u8(...codes);
    return this;
  }

  doWith(code: number, operands: Uint8Array): this {
    this.endPush();
    this.bytes.u8(code).u16(operands.length).append(operands);
    return this;
  }

  /** Skips `block` when the value on the stack is true. */
  unless(block: Uint8Array): this {
    return this.doWith(op.if, new Bytes().u16(block.length).finish()).append(block);
  }

  append(code: Uint8Array): this {
    this.endPush();
    this.bytes.append(code);
    return this;
  }

  finish(): Uint8Array {
    this.endPush();
    return this.bytes.finish();
  }

  private endPush(): void {
    if (this.pushes.length) {
      this.bytes.u8(op.push).u16(this.pushes.length).append(this.pushes.finish());
      this.pushes.clear();
    }
  }
}

function unsupported(node: Node, what: string = node.type): never {
  throw new Error(`the test movies' ActionScript compiler has no ${what} (at character ${node.start})`);
}

const isExpression = (node: Node | null): node is Expression =>
  !!node && node.type !== 'SpreadElement' && node.type !== 'Super' && node.type !== 'PrivateIdentifier';

function expression(code: Code, node: Node | null): void {
  if (!isExpression(node)) {
    throw new Error("the test movies' ActionScript compiler has no holes, spreads or super");
  }

  switch (node.type) {
    case 'Literal':
      if (node.regex || node.bigint) {
        unsupported(node, 'such literal');
      }

      code.push(node.value as Value);
      break;
    case 'Identifier':
      if (node.name === 'undefined') {
        code.push(undefined);
      } else {
        code.push(node.name).do(op.getVariable);
      }

      break;
    case 'ThisExpression':
      code.push('this').do(op.getVariable);
      break;
    case 'MemberExpression':
      member(code, node);
      code.do(op.getMember);
      break;
    case 'CallExpression':
      call(code, node.callee, node.arguments, { named: op.callFunction, member: op.callMethod });
      break;
    case 'NewExpression':
      call(code, node.callee, node.arguments, { named: op.newObject, member: op.newMethod });
      break;
    case 'ArrayExpression':
      list(code, node.elements);
      code.do(op.initArray);
      break;
    case 'ObjectExpression':
      for (const property of node.properties) {
        if (property.type !== 'Property' || property.key.type !== 'Identifier' || property.computed) {
          unsupported(property);
        }

        code.push(property.key.name);
        expression(code, property.value);
      }

      code.push(node.properties.length).do(op.initObject);
      break;
    case 'FunctionExpression':
      defineFunction(code, node, '');
      break;
    case 'UnaryExpression':
      if (node.operator === '-' && node.argument.type === 'Literal') {
        code.push(-Number(node.argument.value));
      } else if (node.operator === '!') {
        expression(code, node.argument);
        code.do(op.not);
      } else {
        unsupported(node, `unary ${node.operator}`);
      }

      break;
    case 'BinaryExpression':
      expression(code, node.left);
      expression(code, node.right);
      code.do(...(BINARY[node.operator] ?? unsupported(node, node.operator)));
      break;
    case 'LogicalExpression': {
      const right = new Code().do(op.pop);
      expression(right, node.right);
      expression(code, node.left);
      code.do(op.duplicate);
      if (node.operator === '&&') {
        code.do(op.not);
      } else if (node.operator !== '||') {
        unsupported(node, node.operator);
      }

      code.unless(right.finish());
      break;
    }

    default:
      unsupported(node);
  }
}

/** Pushes the object and the name of `object.name` or `object[name]`. */
function member(code: Code, node: MemberExpression): void {
  expression(code, node.object);
  if (node.computed) {
    expression(code, node.property);
  } else if (node.property.type === 'Identifier') {
    code.push(node.property.name);
  }
}

/** Pushes the values, the first on top, and how many there are. */
function list(code: Code, values: (Node | null)[]): void {
  for (const value of [...values].reverse()) {
    expression(code, value);
  }

  code.push(values.length);
}

function call(code: Code, callee: Node, args: Node[], kind: { named: number; member: number }): void {
  list(code, args);
  if (callee.type === 'Identifier') {
    code.push((callee as Identifier).name).do(kind.named);
  } else if (callee.type === 'MemberExpression') {
    member(code, callee as MemberExpression);
    code.do(kind.member);
  } else {
    unsupported(callee, 'call of that');
  }
}

function defineFunction(code: Code, node: FunctionNode, name: string): void {
  if (node.body.type !== 'BlockStatement') {
    unsupported(node);
  }

  const body = block(node.body.body);
  const header = new Bytes().string(name).u16(node.params.length);
  for (const parameter of node.params) {
    if (parameter.type !== 'Identifier') {
      unsupported(parameter);
    }

    header.string(parameter.name);
  }

  code.doWith(op.defineFunction, header.u16(body.length).finish()).append(body);
}

/** target = value() */
function assign(code: Code, target: Node, value: () => void): void {
  if (target.type === 'Identifier') {
    code.push((target as Identifier).name);
    value();
    code.do(op.setVariable);
  } else if (target.type === 'MemberExpression') {
    member(code, target as MemberExpression);
    value();
    code.do(op.setMember);
  } else {
    unsupported(target, 'assignment to that');
  }
}

/** The functions of the timeline that are actions of their own. */
function timelineAction(code: Code, node: Expression): boolean {
  if (node.type !== 'CallExpression' || node.callee.type !== 'Identifier') {
    return false;
  }

  const args = node.arguments;
  switch (node.callee.name) {
    case 'stop':
      code.do(op.stop);
      return true;
    case 'gotoAndStop':
      if (args[0].type !== 'Literal' || typeof args[0].value !== 'number') {
        unsupported(node, 'gotoAndStop of a computed frame');
      }

      code.doWith(op.gotoFrame, new Bytes().u16(args[0].value - 1).finish());
      return true;
    case 'trace':
      expression(code, args[0]);
      code.do(op.trace);
      return true;
    case 'set':
      expression(code, args[0]);
      expression(code, args[1]);
      code.do(op.setVariable);
      return true;
    case 'loadVariables': {
      const intoVariables = 0x80;
      expression(code, args[0]);
      expression(code, args[1]);
      code.doWith(op.getUrl, Uint8Array.of(intoVariables));
      return true;
    }

    case 'loadMovieNum': {
      const [url, level] = args.map((one) => (one.type === 'Literal' ? one.value : unsupported(one)));
      code.doWith(
        op.loadLevel,
        new Bytes()
          .string(String(url))
          .string(`_level${String(level)}`)
          .finish(),
      );
      return true;
    }

    default:
      return false;
  }
}

function expressionStatement(code: Code, node: Expression): void {
  if (node.type === 'AssignmentExpression') {
    const { left, right, operator } = node;
    assign(code, left, () => {
      if (operator !== '=') {
        expression(code, left);
      }

      expression(code, right);
      if (operator !== '=') {
        code.do(...(BINARY[operator.slice(0, -1)] ?? unsupported(node, operator)));
      }
    });
  } else if (node.type === 'UpdateExpression') {
    assign(code, node.argument, () => {
      expression(code, node.argument);
      code.push(1).do(node.operator === '++' ? op.add : op.subtract);
    });
  } else if (!timelineAction(code, node)) {
    expression(code, node);
    code.do(op.pop);
  }
}

function statement(code: Code, node: Statement | Node): void {
  const one = node as Statement;
  switch (one.type) {
    case 'ExpressionStatement':
      expressionStatement(code, one.expression);
      break;
    case 'BlockStatement':
      code.append(block(one.body));
      break;
    case 'EmptyStatement':
      break;
    case 'FunctionDeclaration':
      defineFunction(code, one, one.id.name);
      break;
    case 'VariableDeclaration':
      for (const { id, init } of one.declarations) {
        if (id.type !== 'Identifier') {
          unsupported(id);
        }

        code.push(id.name);
        if (init) {
          expression(code, init);
        }

        code.do(init ? op.defineLocal : op.declareLocal);
      }

      break;
    case 'ReturnStatement':
      if (one.argument) {
        expression(code, one.argument);
      } else {
        code.push(undefined);
      }

      code.do(op.return);
      break;
    case 'IfStatement': {
      const then = new Code().append(block([one.consequent]));
      if (one.alternate) {
        const otherwise = block([one.alternate]);
        then.doWith(op.jump, new Bytes().u16(otherwise.length).finish());
        expression(code, one.test);
        code.do(op.not).unless(then.finish()).append(otherwise);
      } else {
        expression(code, one.test);
        code.do(op.not).unless(then.finish());
      }

      break;
    }

    default:
      unsupported(node);
  }
}

/** The byte code of some statements; as in Flash, its functions are there from the start. */
function block(statements: (Statement | Node)[]): Uint8Array {
  const code = new Code();
  const isFunction = (node: Node) => node.type === 'FunctionDeclaration';
  for (const node of [...statements.filter(isFunction), ...statements.filter((one) => !isFunction(one))]) {
    statement(code, node);
  }

  return code.finish();
}

export function compile(source: string): Uint8Array {
  // module syntax would make `this` and reserved words differ
  return block(parse(source, { ecmaVersion: 5, sourceType: 'script' }).body);
}

// Joins the JIT's modules, each with one function exported as "f", into one that exports "f0", "f1", ...
// The JIT (jit/wasm-backend.cpp) numbers all its modules' types alike and gives them the same imports, so the
// functions' bodies go in as they are.

import { encodeText } from '../../../common/wasm-memory';

const HEADER = Uint8Array.of(0, 0x61, 0x73, 0x6d, 1, 0, 0, 0);
const Section = { Type: 1, Import: 2, Function: 3, Export: 7, Code: 10 } as const;

type Bytes = ArrayLike<number>;

/** An unsigned number as wasm writes it (LEB128). */
function encodeNumber(value: number): number[] {
  const bytes: number[] = [];
  do {
    const low = value & 0x7f;
    value >>>= 7;
    bytes.push(value ? low | 0x80 : low);
  } while (value);

  return bytes;
}

/** A module's sections, by number. */
function readSections(module: Uint8Array): Record<number, Uint8Array> {
  const sections: Record<number, Uint8Array> = {};
  let position = HEADER.length;

  while (position < module.length) {
    const id = module[position++];
    let size = 0;
    let shift = 0;
    let byte;
    do {
      byte = module[position++];
      size |= (byte & 0x7f) << shift;
      shift += 7;
    } while (byte & 0x80);

    sections[id] = module.subarray(position, position + size);
    position += size;
  }

  return sections;
}

const sizeOf = (parts: Bytes[]) => parts.reduce((sum, part) => sum + part.length, 0);

function concatenate(parts: Bytes[]): Uint8Array<ArrayBuffer> {
  const all = new Uint8Array(sizeOf(parts));
  let position = 0;
  for (const part of parts) {
    all.set(part, position);
    position += part.length;
  }

  return all;
}

const section = (id: number, parts: Bytes[]): Bytes[] => [[id, ...encodeNumber(sizeOf(parts))], ...parts];

export function mergeModules(modules: Uint8Array[]): Uint8Array<ArrayBuffer> {
  const sections = modules.map(readSections);
  const count = encodeNumber(modules.length);

  // each one's types are the first of the longest list's
  const types = sections
    .map((own) => own[Section.Type])
    .reduce((longest, own) => (own.length > longest.length ? own : longest));

  // each list begins with its length: 1, a byte
  const withoutCount = (id: number) => sections.map((own) => own[id].subarray(1));

  const exported = sections.map((_, i) => {
    const name = encodeText('f' + i);
    return [name.length, ...name, 0, ...encodeNumber(i)];
  });

  return concatenate([
    HEADER,
    ...section(Section.Type, [types]),
    ...section(Section.Import, [sections[0][Section.Import]]),
    ...section(Section.Function, [count, ...withoutCount(Section.Function)]),
    ...section(Section.Export, [count, ...exported]),
    ...section(Section.Code, [count, ...withoutCount(Section.Code)]),
  ]);
}

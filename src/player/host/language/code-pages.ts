// Windows code pages (System.useCodePage, readMultiByte and writeMultiByte, SWF 5 text).

import type { HostContext, HostImports } from '../context';

/** By TextDecoder's label. */
const LABELS: Record<number, string> = {
  874: 'windows-874',
  932: 'shift_jis',
  936: 'gbk',
  949: 'euc-kr',
  950: 'big5',
  1252: 'windows-1252',
  10000: 'macintosh',
  10007: 'x-mac-cyrillic',
  20866: 'koi8-r',
  20932: 'euc-jp',
  21866: 'koi8-u',
  38598: 'iso-8859-8-i',
  51932: 'euc-jp',
  51936: 'gbk',
  51949: 'euc-kr',
  54936: 'gb18030',
};

const UNKNOWN = -1;

/** None for Latin-1 itself, which the caller does. */
function labelOf(codePage: number): string | null {
  if (LABELS[codePage]) {
    return LABELS[codePage];
  }

  if (codePage >= 1250 && codePage <= 1258) {
    return 'windows-' + codePage;
  }

  const isIso8859 = codePage >= 28592 && codePage <= 28606 && ![28601, 28602].includes(codePage);
  return isIso8859 ? 'iso-8859-' + (codePage - 28590) : null;
}

type Encoder = Map<string, number[]>;
const encoders = new Map<string, Encoder>();

/** The browser only decodes: this decodes every sequence of one and two bytes to find the way back. */
function encoderFor(label: string): Encoder {
  const known = encoders.get(label);
  if (known) {
    return known;
  }

  const encoder: Encoder = new Map();
  const decoder = new TextDecoder(label);

  const add = (...bytes: number[]) => {
    const text = decoder.decode(new Uint8Array(bytes));
    const isOneCharacter = text.length === (text.codePointAt(0)! > 0xffff ? 2 : 1);
    if (isOneCharacter && text !== '\ufffd' && !encoder.has(text)) {
      encoder.set(text, bytes);
    }
  };

  for (let byte = 0; byte < 256; byte++) {
    add(byte);
  }

  if (/jis|gb|euc|big5/.test(label)) {
    for (let lead = 0x81; lead < 0xff; lead++) {
      // NEC's copies of IBM's extensions: Windows writes the originals
      if (label === 'shift_jis' && (lead === 0xed || lead === 0xee)) {
        continue;
      }

      for (let trail = 0x40; trail < 0xff; trail++) {
        add(lead, trail);
      }
    }
  }

  encoders.set(label, encoder);
  return encoder;
}

/** `substitute`: the byte for a character the page lacks; 0: it is left out. */
function encode(label: string, text: string, substitute: number): Uint8Array {
  const encoder = encoderFor(label);
  const bytes: number[] = [];

  for (const character of text) {
    // Windows' best fit: the letter without its accent
    const found = encoder.get(character) ?? encoder.get(character.normalize('NFKD')[0]);
    bytes.push(...(found ?? (substitute ? [substitute] : [])));
  }

  return new Uint8Array(bytes);
}

export function createCodePages({ memory }: HostContext) {
  const imports: HostImports = {
    host_decode: (codePage: number, at: number, length: number, out: number, max: number) => {
      const label = labelOf(codePage);
      if (!label) {
        return UNKNOWN;
      }

      const text = new TextDecoder(label).decode(memory.copy(at, length));
      if (out) {
        const units = memory.uint16(out, max);
        for (let i = 0; i < max; i++) {
          units[i] = text.charCodeAt(i);
        }
      }

      return text.length;
    },

    host_encode: (
      codePage: number,
      at: number,
      length: number,
      substitute: number,
      out: number,
      max: number,
    ) => {
      const label = labelOf(codePage);
      if (!label) {
        return UNKNOWN;
      }

      const bytes = encode(label, memory.utf16(at, length), substitute);
      if (out) {
        memory.write(out, bytes.subarray(0, max));
      }

      return bytes.length;
    },
  };

  return { imports };
}

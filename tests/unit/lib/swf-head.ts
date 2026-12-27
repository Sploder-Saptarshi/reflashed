// The start of a SWF's body, by Adobe's SWF File Format Specification: a RECT, the frame rate and count, then tags.

/** RECT: 5 bits say how many bits each of Xmin, Xmax, Ymin, Ymax has; they are signed, the highest bit first. */
export function rect(bits: number, ...values: number[]): Buffer {
  const text =
    bits.toString(2).padStart(5, '0') +
    values.map((value) => BigInt.asUintN(bits, BigInt(value)).toString(2).padStart(bits, '0')).join('');
  const bytes = text.padEnd(Math.ceil(text.length / 8) * 8, '0').match(/.{8}/g)!;
  return Buffer.from(bytes.map((byte) => parseInt(byte, 2)));
}

/** RECORDHEADER: the code in the upper 10 bits, the length in the lower 6; 63 means a long length follows. */
export function tag(code: number, content: number[] | Buffer, isLong = content.length >= 63): Buffer {
  const head = Buffer.alloc(isLong ? 6 : 2);
  head.writeUInt16LE((code << 6) | (isLong ? 63 : content.length));
  if (isLong) {
    head.writeUInt32LE(content.length, 2);
  }

  return Buffer.concat([head, Buffer.from(content)]);
}

/** A stage of 550 by 400 pixels unless said otherwise, at 29.5 frames a second (8.8 fixed point), 300 frames. */
export function body(stage = rect(15, 0, 11000, 0, 8000), ...tags: Buffer[]): Buffer {
  return Buffer.concat([stage, Buffer.from([0x80, 29, 0x2c, 0x01]), ...tags, tag(1, []), tag(0, [])]);
}

/** The file: signature, version, the length of the whole file uncompressed, and the body. */
export function swf(signature: 'FWS' | 'CWS', version: number, content: Buffer, stored = content): Buffer {
  const head = Buffer.alloc(8);
  head.write(signature);
  head[3] = version;
  head.writeUInt32LE(8 + content.length, 4);
  return Buffer.concat([head, stored]);
}

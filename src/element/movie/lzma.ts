// The start of an LZMA stream, for the header of a compressed SWF: the algorithm of the LZMA SDK's small decoder. The
// packages there are decode a whole file, and a SWF's has another header.

/** `src`: the 5 property bytes, then the raw stream. Decodes `outLen` bytes; the output is the dictionary. */
export function decodeLzma(src: Uint8Array, outLen: number): Uint8Array {
  const lc = src[0] % 9;
  const t = (src[0] / 9) | 0;
  const lp = t % 5;
  const pb = (t / 5) | 0;
  let p = 6;
  let range = 0xffffffff;
  let code = 0;
  for (let i = 0; i < 4; i++) {
    code = code * 256 + src[p++];
  }

  const IS_MATCH = 0;
  const IS_REP = 192;
  const IS_REP_G0 = 204;
  const IS_REP_G1 = 216;
  const IS_REP_G2 = 228;
  const IS_REP0_LONG = 240;
  const POS_SLOT = 432;
  const SPEC_POS = 688;
  const ALIGN = 803;
  const LEN_CODER = 819;
  const REP_LEN_CODER = 1333;
  const LITERAL = 1847;
  const probs = new Uint16Array(LITERAL + (0x300 << (lc + lp))).fill(1024);

  const normalize = () => {
    if (range < 16777216) {
      range *= 256;
      code = code * 256 + (src[p++] | 0);
    }
  };

  const bit = (i: number): number => {
    const prob = probs[i];
    const bound = (range >>> 11) * prob;

    let b;
    if (code < bound) {
      range = bound;
      probs[i] = prob + ((2048 - prob) >> 5);
      b = 0;
    } else {
      range -= bound;
      code -= bound;
      probs[i] = prob - (prob >> 5);
      b = 1;
    }

    normalize();
    return b;
  };

  const bitTree = (o: number, n: number) => {
    let m = 1;
    for (let i = 0; i < n; i++) {
      m = (m << 1) | bit(o + m);
    }

    return m - (1 << n);
  };

  const reverseTree = (o: number, n: number) => {
    let m = 1;
    let s = 0;
    for (let i = 0; i < n; i++) {
      const b = bit(o + m);
      m = (m << 1) | b;
      s |= b << i;
    }

    return s;
  };

  const readLength = (B: number, posState: number): number =>
    !bit(B)
      ? bitTree(B + 2 + (posState << 3), 3)
      : !bit(B + 1)
        ? 8 + bitTree(B + 130 + (posState << 3), 3)
        : 16 + bitTree(B + 258, 8);

  const out = new Uint8Array(outLen);
  let pos = 0;
  let state = 0;
  let rep0 = 0;
  let rep1 = 0;
  let rep2 = 0;
  let rep3 = 0;
  while (pos < outLen) {
    const posState = pos & ((1 << pb) - 1);
    if (!bit(IS_MATCH + (state << 4) + posState)) {
      const base =
        LITERAL + 0x300 * (((pos & ((1 << lp) - 1)) << lc) + ((pos ? out[pos - 1] : 0) >> (8 - lc)));
      let s = 1;
      if (state >= 7) {
        let matchByte = out[pos - rep0 - 1];
        do {
          const m = (matchByte >> 7) & 1;
          matchByte <<= 1;
          const b = bit(base + ((1 + m) << 8) + s);
          s = (s << 1) | b;
          if (m !== b) {
            break;
          }
        } while (s < 256);
      }

      while (s < 256) {
        s = (s << 1) | bit(base + s);
      }

      out[pos++] = s & 255;
      state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
      continue;
    }

    let length;
    if (bit(IS_REP + state)) {
      if (!bit(IS_REP_G0 + state)) {
        if (!bit(IS_REP0_LONG + (state << 4) + posState)) {
          state = state < 7 ? 9 : 11;
          out[pos] = out[pos - rep0 - 1];
          pos++;
          continue;
        }
      } else {
        let d;
        if (!bit(IS_REP_G1 + state)) {
          d = rep1;
        } else {
          if (!bit(IS_REP_G2 + state)) {
            d = rep2;
          } else {
            d = rep3;
            rep3 = rep2;
          }

          rep2 = rep1;
        }

        rep1 = rep0;
        rep0 = d;
      }

      length = readLength(REP_LEN_CODER, posState);
      state = state < 7 ? 8 : 11;
    } else {
      rep3 = rep2;
      rep2 = rep1;
      rep1 = rep0;
      length = readLength(LEN_CODER, posState);
      state = state < 7 ? 7 : 10;
      const slot = bitTree(POS_SLOT + (Math.min(length, 3) << 6), 6);
      if (slot < 4) {
        rep0 = slot;
      } else {
        const extraBits = (slot >> 1) - 1;
        let d = (2 | (slot & 1)) * 2 ** extraBits;
        if (slot < 14) {
          d += reverseTree(SPEC_POS + d - slot - 1, extraBits);
        } else {
          let v = 0;
          for (let i = 0; i < extraBits - 4; i++) {
            range = Math.floor(range / 2);
            let b = 0;
            if (code >= range) {
              code -= range;
              b = 1;
            }

            v = v * 2 + b;
            normalize();
          }

          d += v * 16 + reverseTree(ALIGN, 4);
        }

        rep0 = d;
      }

      if (rep0 === 0xffffffff) {
        break;
      }
    }

    for (length += 2; length-- > 0 && pos < outLen;) {
      out[pos] = out[pos - rep0 - 1];
      pos++;
    }
  }

  return out;
}

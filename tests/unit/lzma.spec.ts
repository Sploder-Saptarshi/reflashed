// The start of an LZMA stream (src/element/movie/lzma.ts) against another implementation: the streams below are
// Python's `lzma.compress(data, FORMAT_ALONE)` without the 8 bytes of its size, of `original()` with the properties
// lc 3, lp 0, pb 2 (those of a SWF) and lc 0, lp 2, pb 0, and of `turns()`. The data has literals, runs, and copies
// from near and far.

import { expect, test } from '@playwright/test';
import { decodeLzma } from '../../src/element/movie/lzma';
import { createRandom } from '../lib/random';

const LENGTH = 3000;

function original(): Buffer {
  const random = createRandom(7);
  const words = ['stage', 'frame', 'sprite', 'shape', ' ', '\n', 'Flash', '_root.', 'gotoAndPlay'];
  const out: number[] = [];
  while (out.length < LENGTH) {
    const kind = random(8);
    if (kind < 4) {
      out.push(...Buffer.from(words[random(words.length)]));
    } else if (kind === 4) {
      out.push(...Array<number>(2 + random(40)).fill(random(256)));
    } else if (kind === 5 && out.length > 300) {
      const from = out.length - [17, 130, 300, 1 + random(out.length - 1)][random(4)];
      const length = 3 + random(40);
      for (let i = 0; i < length; i++) {
        out.push(out[from + i]);
      }
    } else {
      for (let left = 1 + random(12); left; left--) {
        out.push(random(256));
      }
    }
  }

  return Buffer.from(out.slice(0, LENGTH));
}

const SWF_PROPERTIES = Buffer.from(
  [
    'XQAAAAQAOZ0IRgnak42jgulaHjGbHkAZToxLAjsXH09Hgt8t0CgqRZ1lXCFS85/AngNOo7JFy8AtlTid1ZWq59NN0lw7aQOFdErO',
    'TZoKoH/7rF79N0QXrzk32aSBV/gEUCzvv1FRxfyKQZcNWmZfGqnZO67rqkXHVk2RCh3L1ls8UWNU7bb3Wl7bB2hZ6VeNj9cMnl8q',
    'nLbyx1xqznv7mrabLUrYQrnYplvZoNH9c5j8QO0P/kGu+z5rFqmd0OtIQI/F5ULcUymMWZE3DUightGR2zrelmTYTLASFxMaBP7z',
    'o9mrPOzEbjUxf7inzTH8Xh3OmJU+Pba2ZmSalcvsY4G0LkjoMt5VqHr+slvN+7g+iFxbGIIOkBC2sSJynXHJFF2y5orZ1OpcInRH',
    '01h0be41084AQaKUzfI6q1y2peqc2t1gpiWMUJewXcGVe7Hlo+L/dpwdcnNM32BvOMuFTyVy5cFjxudqX2+uyODdZYm1XvZ40aKx',
    'CDd/sDV8Q55xiGP3n6p8gdMPZ60emc9/g3XoXBqLNwEQVXq2KRdz9R1TUgHPzkO/dGEFnIHdp9uZ9r63QOhi/7pmACZ4zYgRrGh2',
    'Tk39XpuVYfchwhlfhhYZSpQNMnhWBOFqHQBBZYo/SiqOHvF1DQrol4KDq4/c5JXE2tC9lFNzBaiwuytSjio4DFHgtrWEBXbO+7QM',
    'llVt+oAJyZOt7OgqcmXv3V1TxMXb0k85PZtj29OO8clMzIuHR7TF4P2x2eRxkXpXC10kq0SLSRQZHP/XahRACoZMVkqbjhCYHHaF',
    'e0OicC/myn+61qW3U9/90QJHkzOvszOLJCT2bvDe3aRDoe0o6WewW3OEi3iYeMnu6M0+xqKz3grRXTt/MMRXxD2GjhyAwSFJ50Bv',
    'RbC3rj3ETCnLzUzSpm9oPLYiw67uTso9CZvYnAVtOJAft9mEp4IoJdUL2m+aOqE92aTmOK+71lQTmXZu1CfYEQ9nkkp/QvMUbZCF',
    'B+F/dEXGr+pNipRN1fvj6ckMmpS9CmHzq7OcFm8ZKf4+5UVXxR+k2V4J/V9EyR3hTA7ydhols3b5fJhxTCIKqkI6t3su86lhNVfJ',
    'wdeOpr/mFsSVaF2EU+NBaabjCshJlrNg1N7VtfZ27nK29OPxX2r9Xop6dCA9VY4liuwPJc5v6Csgjw9YscZlPCwlaqXgCBilELBC',
    '3B9iNb3h5GjHrH/5MUBcxAEFZ1Jj4PE8PgZp0Ku43TIg4dpFAVL94+OqCwtrYUSQBCSfOJGzHLOp8VDATrB0t/CnO53pFzyeBXAG',
    'nlkgKLMSvcjDU7xRMylIyRTKW2m7PXQuRZ5ZSKEchaNoEFFCyvg+FrssU4MZ/IxyncBjj/n/8cvKmiJHK6qy7RpjQjNDCwLBSioN',
    'KhGQyGqged1hSMRRHO5oA2TFT4dwBbDBNmz/8ZC/eg==',
  ].join(''),
  'base64',
);

const OTHER_PROPERTIES = Buffer.from(
  [
    'EgAAAAQAOZ3xTaMBp1mweawn3t/x/3v4XicKzVUg0qwWOmYvfHU4Mow3kMyqdiP5I9SxbV9rG7b8nPojHatzpXaTpiSobZYZ4pN8',
    'BrjcCoB8Ka7fSAdNRRq69aFljIttKnMlUO+cJ+780FHnmiypNYT2kgKHzRSmZ9eKK/G8ACvKaVTeT6k4o66TM6HfDw+tRc4zJaTN',
    'AhjlCvL7z2UP2SEYCLCk2IZJqunO02tIAj3eRzXRbMZ6SjFMGPfiWRsvilP76vN/p55hqXQjQo24MmcpVW5HuSp13BGLOuCEKNuQ',
    'dUuFyeAAEeqZmI57Z6Qeayp8/v/m1ee2AAzag/aIMH28FQgRDNwtsZ1cQKjVq3+F22cOB4+bjDJbWELJ/XfTPQ9a+Q0dV4V4kroy',
    'aZQy8pAQjn5+GAGsKTAsK6sDuSQ0Ane18bMRKUylS5h5Eo4xz/l3MfFAbKOKuEXVWbOA4Q7R/1l6RGX/8nBLr7MuUOsfKfoghtHB',
    'fgY88kZ0Y/ADHyKy9OBhtO79H/KSm+FSjyI1jpVhVdlL0cQtFxgFitrJOBVzOhSUA+F1ss3nt0qIcKlSUA+hXW6sKjRlpkPEtD8t',
    'yG9+S2D23U1sKVcHp7lHUdeqTXgux+o65do5mm3jPZKRHRh1EcUhhLCLa0epIPwJwvj5NChY8ev0Xgbe7lDw/VLP0R6o8TshTyYL',
    'ZtBcnRT2Mf08KkViKlNPvAkOn5J4rAGImH5vH6YKROJXoVuOWeA8K/Z8yZpC7PBvhd58cgEMfyrTFtcrdi37q1W34l23/8xRT+sG',
    'UdNiehOuImSzuIprCZ/9KnCDUGPN1JkcfgbqCdMw30JZN1XRYrjoKUJKQu1MsbfkZD+SSfn5bRF+lqpWWMI+b7vpuiUQzr1YHGrU',
    'qGKU9v89ui6PfBNozWQpsQVSvycZ1lkJQrL9bg1HqNN1GRlpStANJwEBHUfnqHHXeLzC2vXgTDOUWGTmbTdLH8hipMLwS41l6BD4',
    'pMN4ItEypRe59NK3GdTiyNAQi3I2hMvq5MBFOJDtt8V2EDDLkdblRDtwWDZIdiyWpWcCddQybMKb969HheJpbj4gkfchHjLFIpFR',
    '8ZFbQ97+Iwm2swDlkQ58WsvgjaAIIc2G8zk+TLpu6wknlgSoDa8fko9nzbWD3ISgQRZK49Bhvjf+5Oe8Sg/0w6Wf/qb+wwycfGA3',
    '/fDGc/J7RlDGsNt6wCyGjPEUmnj+gEb3Vv7jpoSR1NNk8TP6O8vJpzXynLZKm2D96df0r1adZLV82giSCRCx9//lEOvytanYk1aw',
    'tRX43nq9C7q9jUx+13mbK3ZsCWH2CoQtrKts1/PlDiFvI6Er3rYcUtfH7i72j6igVyR61HwHqNtyZ+o/0rEjlqgxVj/B5YS0pUjJ',
    'nyO+8izkGpClVOhYGTDIE7//10hQZA==',
  ].join(''),
  'base64',
);

// data in which the same few distances come back in turn, so that the coder names them by their place in its list
function turns(): Buffer {
  const random = createRandom(1);
  const out = Array.from({ length: 700 }, () => random(256));
  const distances = [211, 337, 463, 601];
  let turn = 0;
  while (out.length < 2000) {
    turn = random(4) ? (turn + 3) % 4 : random(4);
    for (let left = 5 + random(12); left; left--) {
      out.push(out[out.length - distances[turn]]);
    }
    out.push(random(256));
  }

  return Buffer.from(out.slice(0, 2000));
}

const TURNS = Buffer.from(
  [
    'XQAAAAQAUAAMdvXInspp3YP0GmSUinGtkKY00O4/G79eScA/1FYuOJVBxjqJKzF4o3OgkLnLqPuklHJTQSCv7+y1OsDWtAgNNDGe',
    'v6OqJvBSSpJQtMEQvVDJCRmsGvH/9Vqk/SeKblHFk7vjjZwlnBnp+VzCDAV+HWnnG4mTVWF4Cep7gyPczUUaKvpPIdJhVVCz+aqK',
    'VO8/JYetqemCeowvTTqI9RmAoD7GXQr5oJqWJgcyp45kA83O+KxssowqbfnrmEJoGEvB2vctOftfyor68RdIkLeUZ4yrC9Ei0AYZ',
    '7Ug/PxC47CuCE5NXFLQubnr5l3LvbtoU7iNMqxk/oyo64Zi3OWH86KC3yTp73sqpbYP/EhM4wwq1Zld8WGwt4vFk3ZZOk7n7yMSL',
    'BABWkrTS8/+Rzb19PbCmPA7aHm+QpYw5FEkJ2LhoWUgHTNG7dNat6PjCGxcHBG3E23ZLUv3LVj67LYdtllgtzAFJupFx/vRJ6VpF',
    'blrKEN6KZqtWReY/Yt8O79uphwfP1hZdqaYgpbMPcEX0i1t2sjjfDYZodhB2Wc0KbGbAFwsdw7zwoZykWpVZy+RQJgVyxQB6G4Qp',
    'FG7P5LEKCKXxTe/RiXNMpXmzybFrbYqNKV4qpqNHJwkMZKS24jpnNS+oa57sMyrJ/t8cCPQPOWRlgraEzG3HazGnNPv0lPq96RFp',
    '8Qg2N6LaCA+rwAsOOCCD0TF41nAaWfbnTsxlxuGNolURYwcAbVNy2PVwTzRweXe7Qt9H8zY0MTwRzX7pmlP33idzUPo5uZD6Wwoi',
    'tw7FDlA4HvNrEA+RTwWQKk2/FNg5xsSok/gSx+A5kneLgSHIVSUHI3YXmfapoUsKtuK0qVGZDTddPnpSBYuFmtgkpT+TaLxve5xs',
    '4e6Yss8mT5xTJ5vBjAYqyvi0qwupoI6MV9Cti1ISnWH5qjER/n56DTXSkBmSM/W+yHDLp8HO/3Wpox5VRFrtKOsauMai61szsWYn',
    'i2Mtu3etBCv6z7k0bgULEultmXcKrox8lW+Foei4gCZAcfW3zblLIciV9j7J4Vp1Vw0v7yk5DAEHgKXjKbc+8iqyxkGbbpNT6aUs',
    'M+hanAeX7q1ufh6yk+Oa/w2bsiAjLECSoR1Op0FKUboIVZMBxeVinOFcZsjMYGgPrCHsL2lhMBOUavYvAtjEwSeDuqbKurUNwTJ5',
    '2v6yKT8Aw3wTyGBtaaS85fUjBvPNizZIMLE5YdbB6jCDKt0psGKgh60Q7WXU1SDc2zQ0N2w8o+7MkP/9Qv5A',
  ].join(''),
  'base64',
);

for (const [name, stream] of [
  ['lc 3, lp 0, pb 2', SWF_PROPERTIES],
  ['lc 0, lp 2, pb 0', OTHER_PROPERTIES],
] as const) {
  test(`decodes a stream with ${name}`, () => {
    expect(Buffer.from(decodeLzma(stream, LENGTH))).toEqual(original());
  });
}

test('decodes copies from distances used before', () => {
  expect(Buffer.from(decodeLzma(TURNS, 2000))).toEqual(turns());
});

test('decodes only as much as is asked for', () => {
  for (const length of [1, 17, 1000]) {
    expect(Buffer.from(decodeLzma(SWF_PROPERTIES, length)), `${length}`).toEqual(
      original().subarray(0, length),
    );
  }
});

// a movie that is still loading, or a broken one: it must end, and give what was there
test('a stream that is cut off gives the start of the data', () => {
  const out = Buffer.from(decodeLzma(SWF_PROPERTIES.subarray(0, 500), LENGTH));
  expect(out.length).toBe(LENGTH);
  expect(out.subarray(0, 1000)).toEqual(original().subarray(0, 1000));
});

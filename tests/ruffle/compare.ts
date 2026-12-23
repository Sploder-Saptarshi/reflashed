// Compares what a movie traced here with a test's recorded output, which comes from Adobe's debug player.

import type { Approximations, RuffleCase } from './cases';
import type { TraceResult } from './protocol';

export type Verdict =
  /** The same. */
  | 'PASS'
  /** The same but for what release players leave out, and the movie's address. */
  | 'LOOSE'
  /** The same, then lines from after the test's last tick: Ruffle stops there, the player here goes on. */
  | 'MORE'
  | 'FAIL'
  /** The player stopped with an error. */
  | 'STOP';

/**
 * Without what release players print differently: they have no text after "Error #NNNN", no stack and no warnings. And
 * Ruffle prints a lone surrogate as three characters.
 */
const asRelease = (text: string) =>
  text
    .replace(/\uFFFD+/g, '\uFFFD')
    .replace(/http:\/\/localhost:\d+\/t\/(?:[\w.%-]+\/)*/g, 'file:///')
    .replace(/\bstatus([=: ]+)200\b/g, 'status$10')
    .replace(/^Warning: [^\n]*\n?/gm, '')
    .replace(/^(?:Parameters of primitive types are no longer coerced|In strict mode)[^\n]*\n?/gm, '')
    .replace(/(Error #\d+)(: |\b)[^\n]*/g, '$1')
    .replace(/^\s+at [^\n]*\n?/gm, '');

/** A form's boundary is another one each time. */
export const withoutBoundary = (text: string) =>
  text.replace(/-{10,}[A-Za-z0-9]{20,40}(?=--|\\r|\r|\n|$)/gm, '----------BOUNDARY');

const NUMBER = /[-+]?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?/gi;
const LEAST_TOLERANCE = 1e-15;

/** The same but for numbers within the test's tolerance. */
function isNear(a: string, b: string, tolerance: Approximations | undefined): boolean {
  if (!tolerance) {
    return false;
  }

  const epsilon = Math.max(tolerance.epsilon ?? 0, LEAST_TOLERANCE);
  const relative = Math.max(tolerance.max_relative ?? 0, LEAST_TOLERANCE);
  const isClose = (x: number, y: number) =>
    Math.abs(x - y) <= Math.max(epsilon, relative * Math.max(Math.abs(x), Math.abs(y)));

  const theirs = b.split('\n');
  const ours = a.split('\n');
  return (
    ours.length === theirs.length &&
    ours.every((line, i) => {
      if (line === theirs[i]) {
        return true;
      }

      if (line.replace(NUMBER, '#') !== theirs[i].replace(NUMBER, '#')) {
        return false;
      }

      const numbers = theirs[i].match(NUMBER) ?? [];
      return (line.match(NUMBER) ?? []).every((x, j) => isClose(Number(x), Number(numbers[j])));
    })
  );
}

/** getStackTrace() of a movie below SWF 18 is null in release players. */
function isNullForStack(line: string, theirs: string): boolean {
  if (!line.endsWith('null')) {
    return false;
  }

  const before = line.slice(0, -'null'.length);
  return theirs.startsWith(before) && /^\w*Error\b/.test(theirs.slice(before.length));
}

function isSameAsRelease(a: string, b: string): boolean {
  const ours = asRelease(a).split('\n');
  const theirs = asRelease(b).split('\n');
  return (
    ours.length === theirs.length &&
    ours.every((line, i) => line === theirs[i] || isNullForStack(line, theirs[i]))
  );
}

function goesOnAfterTheEnd({ out, late }: TraceResult, { expected, input }: RuffleCase): boolean {
  const lines = out.split('\n');
  const { length } = expected.split('\n');
  return (
    !input &&
    lines.length > length &&
    late !== null &&
    late <= length &&
    isSameAsRelease(lines.slice(0, length).join('\n'), expected)
  );
}

export function judge(result: TraceResult, test: RuffleCase): Verdict {
  const { out, err } = result;
  const { expected, approximations } = test;

  if (out === expected || isNear(out, expected, approximations)) {
    return 'PASS';
  }

  if (err) {
    return 'STOP';
  }

  if (isSameAsRelease(out, expected) || isNear(asRelease(out), asRelease(expected), approximations)) {
    return 'LOOSE';
  }

  return goesOnAfterTheEnd(result, test) ? 'MORE' : 'FAIL';
}

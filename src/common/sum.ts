/** Not with reduce(): Prototype.js has another one, without a function. */
export function sum(numbers: Iterable<number>): number {
  let all = 0;
  for (const number of numbers) {
    all += number;
  }

  return all;
}

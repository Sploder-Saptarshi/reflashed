/**
 * What `make` gives for 0, 1, ... `count - 1`. Not Array.from({ length }, make): the page may have replaced
 * Array.from, and Prototype.js's (on kongregate.com, for one) ignores the function.
 */
export function listOf<T>(count: number, make: (index: number) => T): T[] {
  const list: T[] = [];
  for (let i = 0; i < count; i++) {
    list.push(make(i));
  }

  return list;
}

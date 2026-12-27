/**
 * JSON.stringify() for plain data. Arrays and objects have a toJSON() on pages with Prototype.js, which makes
 * JSON.stringify() write them as text.
 */
export function toJSON(value: unknown): string {
  if (Array.isArray(value)) {
    return `[${value.map(toJSON).join()}]`;
  }

  if (value && typeof value === 'object') {
    const entries = Object.entries(value).filter(([, item]) => item !== undefined);
    return `{${entries.map(([key, item]) => JSON.stringify(key) + ':' + toJSON(item)).join()}}`;
  }

  return JSON.stringify(value) ?? 'null';
}

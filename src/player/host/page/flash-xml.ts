// ExternalInterface's XML, in which Flash and JavaScript pass each other calls and values:
//   <invoke name="f" returntype="xml"><arguments><number>1</number><string>a</string></arguments></invoke>
//
// The parser is our own: Flash writes characters that no XML allows, and DOMParser refuses the whole text for one.

export interface XmlNode {
  tag: string;
  attributes: Record<string, string>;
  children: XmlNode[];
  text: string;
}

const ESCAPES: Record<string, string> = {
  '&': '&amp;',
  '<': '&lt;',
  '>': '&gt;',
  '"': '&quot;',
  "'": '&apos;',
};
const UNESCAPES = Object.fromEntries(
  Object.entries(ESCAPES).map(([character, entity]) => [entity, character]),
);

export const escapeXml = (text: string) => text.replace(/[&<>"']/g, (character) => ESCAPES[character]);
const unescapeXml = (text: string) =>
  text.replace(/&(?:lt|gt|quot|apos|amp);/g, (entity) => UNESCAPES[entity]);

/**
 * A JavaScript value for Flash. Functions are null, and an object the second time it comes: it may be inside itself.
 */
export function toFlashXml(value: unknown, seen = new Set<object>()): string {
  switch (typeof value) {
    case 'undefined':
      return '<undefined/>';
    case 'boolean':
      return `<${value}/>`;
    case 'number':
      return `<number>${value}</number>`;
    case 'string':
      return `<string>${escapeXml(value)}</string>`;
    case 'object':
      break;
    default:
      return '<null/>';
  }

  if (value === null || seen.has(value)) {
    return '<null/>';
  }

  seen.add(value);
  if (value instanceof Date) {
    return `<date>${value.getTime()}</date>`;
  }

  const tag = Array.isArray(value) ? 'array' : 'object';
  // an array's holes count, its other properties do not
  const entries: [string | number, unknown][] = Array.isArray(value)
    ? [...(value as unknown[])].map((item, i) => [i, item])
    : Object.entries(value);
  const properties = entries.map(
    ([key, item]) => `<property id="${escapeXml(String(key))}">${toFlashXml(item, seen)}</property>`,
  );

  return `<${tag}>${properties.join('')}</${tag}>`;
}

/** The JavaScript value of what Flash wrote. */
export function fromFlashXml(node: XmlNode | null | undefined): unknown {
  switch (node?.tag) {
    case 'string':
      return node.text;
    case 'number':
      return Number(node.text);
    case 'true':
      return true;
    case 'false':
      return false;
    case 'null':
      return null;
    case 'date':
      return new Date(Number(node.text));

    case 'array': {
      const array: unknown[] = [];
      for (const { attributes, children } of node.children) {
        array[Number(attributes.id)] = fromFlashXml(children[0]);
      }

      return array;
    }

    case 'object': {
      const object: Record<string, unknown> = {};
      for (const { attributes, children } of node.children) {
        object[attributes.id] = fromFlashXml(children[0]);
      }

      return object;
    }

    default:
      return undefined;
  }
}

const OPENING_TAG = /<([A-Za-z_][\w.-]*)((?:\s+[\w:-]+\s*=\s*(?:"[^"]*"|'[^']*'))*)\s*(\/?)>/y;
const ATTRIBUTE = /([\w:-]+)\s*=\s*(?:"([^"]*)"|'([^']*)')/g;

export function parseFlashXml(source: string): XmlNode | null {
  let position = source.indexOf('<');

  const parseNode = (): XmlNode | null => {
    OPENING_TAG.lastIndex = position;
    const match = OPENING_TAG.exec(source);
    if (!match) {
      return null;
    }

    const [whole, tag, attributes, selfClosing] = match;
    const node: XmlNode = { tag, attributes: {}, children: [], text: '' };

    position += whole.length;
    for (const [, name, inDouble, inSingle] of attributes.matchAll(ATTRIBUTE)) {
      node.attributes[name] = unescapeXml(inDouble ?? inSingle);
    }

    if (selfClosing) {
      return node;
    }

    while (position < source.length) {
      if (source.slice(position, position + 2) === '</') {
        position = source.indexOf('>', position) + 1;
        return node;
      }

      if (source[position] !== '<') {
        const next = source.indexOf('<', position);
        const end = next < 0 ? source.length : next;

        node.text += unescapeXml(source.slice(position, end));
        position = end;
        continue;
      }

      const child = parseNode();
      if (child) {
        node.children.push(child);
      } else {
        position++;
      }
    }

    return node;
  };

  return position < 0 ? null : parseNode();
}

// What the extension's parts say to each other.

import { fromBase64 } from '../../src/common/base64';
import type { PageFetchAnswer } from './channel';

/** From the content script to the background script. */
export type Message = { type: 'options' } | { type: 'player' };

/** Names of the port a movie's request goes through: one request each. */
export const FETCH_PORT = 'fetch';

export interface FetchRequest {
  url: string;
  method?: string;
  headers?: Record<string, string>;
  /** base64 */
  body?: string;
  /** The page is sandboxed; Firefox before 126 does not tell the background script. */
  opaque?: boolean;
}

export interface FetchHead {
  status: number;
  url: string;
  headers: [name: string, value: string][];
}

/** The answer: its head, its bytes in base64 pieces, and the end; or an error. */
export type FetchPart = FetchHead | { bytes: string } | { end: true } | { error: string };

/** Puts an answer's parts together again. */
export function collectParts() {
  let head: FetchHead | null = null;
  const pieces: Uint8Array<ArrayBuffer>[] = [];
  return {
    add(part: FetchPart): void {
      if ('bytes' in part) {
        pieces.push(fromBase64(part.bytes));
      } else if ('status' in part) {
        head = part;
      }
    },
    answer: async (): Promise<PageFetchAnswer> => ({ ...head!, body: await new Blob(pieces).arrayBuffer() }),
  };
}

/** The message of anything thrown. */
export const errorText = (e: unknown) => String((e as Error)?.message || e);

/** An answer's bytes and head as the Response a fetch() gives. */
export function makeResponse(head: FetchHead, body: BodyInit, method = 'GET'): Response {
  const noBody = [101, 204, 205, 304].includes(head.status) || method.toUpperCase() === 'HEAD';
  const response = new Response(noBody ? null : body, {
    status: head.status,
    headers: head.headers.filter(([name]) => !/^content-(encoding|length)/i.test(name)),
  });

  Object.defineProperty(response, 'url', { value: head.url });
  return response;
}

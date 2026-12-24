// The userscript manager's requests, which no page's rules limit.

import { makeResponse } from '../extension/src/messages';

const request = (details: GMRequest) =>
  typeof GM_xmlhttpRequest === 'function' ? GM_xmlhttpRequest(details) : GM.xmlHttpRequest(details);

const parseHeaders = (text: string) =>
  text
    .split(/\r?\n/)
    .map((line) => /^([^:]+):\s*(.*)$/.exec(line))
    .filter((match) => match !== null)
    .map(([, name, value]): [string, string] => [name, value]);

/** fetch() by the manager, never with the visitor's cookies. */
export function managerFetch(url: string, { method = 'GET', headers, body }: RequestInit = {}) {
  return new Promise<Response>((resolve, reject) => {
    const fail = (reason: string) => () => reject(new Error(`${url}: ${reason}`));
    request({
      method,
      url,
      headers: headers as Record<string, string> | undefined,
      data: body ? new Blob([body as BlobPart]) : undefined,
      binary: !!body,
      anonymous: true,
      responseType: 'arraybuffer',
      onload: ({ status, finalUrl, responseURL, responseHeaders, response }) =>
        resolve(
          makeResponse(
            { status, url: finalUrl || responseURL || url, headers: parseHeaders(responseHeaders) },
            response ?? new ArrayBuffer(0),
            method,
          ),
        ),
      onerror: fail('the request failed'),
      ontimeout: fail('no answer'),
      onabort: fail('stopped'),
    });
  });
}

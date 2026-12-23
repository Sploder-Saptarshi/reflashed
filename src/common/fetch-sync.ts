/** Fetches a file at once: the player asks for some in the middle of its work. null when there is none. */
export function fetchBytesSync(url: string): Uint8Array | null {
  const request = new XMLHttpRequest();
  request.open('GET', url, false);
  // each byte becomes a character: a request like this cannot give bytes
  request.overrideMimeType('text/plain; charset=x-user-defined');
  request.send();

  // 0: file:
  if (request.status !== 200 && request.status !== 0) {
    return null;
  }

  const text = request.responseText;
  const bytes = new Uint8Array(text.length);
  for (let i = 0; i < text.length; i++) {
    bytes[i] = text.charCodeAt(i);
  }

  return bytes;
}

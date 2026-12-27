// What a player page reads after its '#' (src/takeover/frame-request.ts), which any page can write.

import { expect, test } from '@playwright/test';
import { readFrameRequest } from '../../src/takeover/frame-request';

const hashOf = (request: unknown) => encodeURIComponent(JSON.stringify(request));

test("of a frame's options only those that a page's frame sends count", () => {
  const sent = {
    url: 'https://a.com/x.swf',
    params: { quality: 'low' },
    set: { volume: 0.5, wheel: 'page' },
  };
  expect(readFrameRequest(hashOf(sent))).toEqual(sent);

  const asked = { ...sent, set: { volume: 0.5, camera: 'allow', pageUrl: 'https://bank.com/', fonts: {} } };
  expect(readFrameRequest(hashOf(asked))?.set).toEqual({ volume: 0.5 });
});

test('a request without options, and text that is not a request', () => {
  expect(readFrameRequest(hashOf({ url: 'https://a.com/x.swf' }))?.set).toEqual({});
  expect(readFrameRequest(hashOf({ set: null }))?.set).toEqual({});
  expect(readFrameRequest('{oops')).toBeNull();
  expect(readFrameRequest('%7B%')).toBeNull();
});

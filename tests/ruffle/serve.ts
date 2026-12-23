import type { TestServer } from '../lib/server';
import { TRACE_SCRIPT } from './bundle';

export const TRACE_PAGE = '/trace.html';

/** Adds the page of the trace tests to a server. */
export function serveTracePage(server: TestServer): void {
  server.file('/trace.js', TRACE_SCRIPT);
  server.page(
    TRACE_PAGE,
    '<!doctype html><meta charset="utf-8"><body style="margin: 0"><script src="/js/player.js"></script><script src="/trace.js"></script>',
  );
}

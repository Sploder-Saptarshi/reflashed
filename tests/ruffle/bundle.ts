// Bundles the page of the trace tests: build/tests/trace.js, which the test server's /trace.html loads.

import esbuild from 'esbuild';
import { BROWSERS } from '../../scripts/bundle';
import path from 'node:path';
import { fromRoot, OUT } from '../../scripts/paths';

export const TRACE_SCRIPT = path.join(OUT, 'tests/trace.js');

export async function bundleTracePage(): Promise<void> {
  await esbuild.build({
    entryPoints: [fromRoot('tests/ruffle/page/index.ts')],
    outfile: TRACE_SCRIPT,
    bundle: true,
    format: 'iife',
    target: BROWSERS,
    logLevel: 'warning',
  });
}

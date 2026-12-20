// node airwasm/player/run.mjs <air_player.wasm> <movie.swf> [ms]: run AIR's iOS player headless on a mock WebGL2,
// with the app bundle ADT would build for the SWF; report GL activity and anything the browser layer lacks.
// Env: TRACE=1 (first send of each ObjC class/selector), VFSTRACE=1 (missing paths), TRACEN=n (trace-fn repeats),
// SOFT=1 (missing imports return 0), STACK=1 (stack on failure), VERBOSE=1.
import fs from 'fs';
import path from 'path';
import { createRequire } from 'module';
const require = createRequire(import.meta.url);
const makeGLES2 = require('../../web/gles2.js');
const { makeAIRGL, mockWebGL2 } = require('../web/airgl.js');
const { makeAIRHost } = require('../web/airhost.js');
const [wasmFile, swfFile, runMs = '3000'] = process.argv.slice(2);
const sigs = { ...JSON.parse(fs.readFileSync(new URL('../../web/gles2_sigs.json', import.meta.url))), ...JSON.parse(fs.readFileSync(new URL('../plat/gl_extra.json', import.meta.url))) };

// TrueType tables from a system font picked by family name
const fontCache = new Map();
function fontTables(name) {
  if (fontCache.has(name)) return fontCache.get(name);
  const n = name.toLowerCase(), bold = /bold/.test(n), mono = /courier|mono/.test(n), serif = /times|serif|georgia/.test(n) && !/sans/.test(n);
  const t = new Map();
  try {
    const b = fs.readFileSync(`/usr/share/fonts/truetype/dejavu/DejaVu${mono ? 'SansMono' : serif ? 'Serif' : 'Sans'}${bold ? '-Bold' : ''}.ttf`), num = b.readUInt16BE(4);
    for (let i = 0; i < num; i++) { const r = 12 + i * 16; t.set(b.readUInt32BE(r), new Uint8Array(b.subarray(b.readUInt32BE(r + 8), b.readUInt32BE(r + 8) + b.readUInt32BE(r + 12)))); }
  } catch (e) { /* no such font */ }
  fontCache.set(name, t); return t;
}
const host = makeAIRHost({
  gl: mockWebGL2(), canvas: null, sigs, makeGLES2, makeAIRGL, fontTables, verbose: process.env.VERBOSE,
  trace: process.env.TRACE, vfsTrace: process.env.VFSTRACE, traceN: +process.env.TRACEN || 3, traceAfter: +process.env.TRACEAFTER || 0, soft: process.env.SOFT,
  out: (fd, s) => (fd === 2 ? process.stderr : process.stdout).write(s),
  saveFile: (name, b) => { fs.writeFileSync('/tmp/' + name, b); console.log('[saved] /tmp/' + name); },
  onThread: () => console.log('[thread] pthread_create refused\n' + new Error().stack.split('\n').slice(3, 12).join('\n')),
});
const inst = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(wasmFile)), host.imports);
host.attach(inst);
host.bundle(path.basename(swfFile), new Uint8Array(fs.readFileSync(swfFile)));

let phase = 'main';
try {
  console.log('main ->', host.boot());
  phase = 'run';
  const end = performance.now() + +runMs; let frames = 0;
  while (performance.now() < end) { if (host.frame() >= 0) frames++; await new Promise((r) => setTimeout(r, 16)); }
  const s = host.stats();
  console.log(`ran ${runMs} ms, ${frames} frame callbacks; GL: ${s.calls} calls, ${s.draws} draws, ${s.presents} presents`);
} catch (e) {
  console.log(`stopped in ${phase}: ${e.message}`);
  if (e instanceof WebAssembly.RuntimeError) { console.log('last messages:'); host.lastMessages(); }
  if (process.env.STACK) console.log(e.stack.split('\n').slice(0, 30).join('\n'));
}
if (host.missing.size) console.log('missing functions called: ' + [...host.missing.keys()].join(' '));

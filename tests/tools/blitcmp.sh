#!/bin/bash
# blitcmp.sh <workdir>: reflashed/plat/blit.c against AIR's own row blit: random rows, lengths, alignments and overlaps
# must give the same bytes. Needs <workdir>/wa/mcbmpcache.o (tools/air/retarget.sh).
set -e
W=$1; D=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
clang --target=wasm32 -O2 -msimd128 -mbulk-memory -ffreestanding -nostdlib -c "$D/reflashed/plat/blit.c" -o "$T/blit.o"
wasm-ld --no-entry --allow-undefined --export=air_orig_PixelBlit32Ato32 --export=_ZL18PixelBlit32Ato32_CRK11BlitContext --export=__heap_base \
  --initial-memory=$((16*1024*1024)) "$T/blit.o" "$W/wa/mcbmpcache.o" -o "$T/cmp.wasm"
node - "$T/cmp.wasm" <<'J'
const m = new WebAssembly.Module(require('fs').readFileSync(process.argv[2])), env = {}, imports = { env };
for (const i of WebAssembly.Module.imports(m)) (imports[i.module] ||= {})[i.name] = i.kind === 'function' ? (() => { throw new Error('called ' + i.name); })
  : i.kind === 'global' ? new WebAssembly.Global({ value: 'i32', mutable: true }, 0) : new WebAssembly.Tag({ parameters: ['i32'] });
const x = new WebAssembly.Instance(m, imports).exports, fs_ = [x.air_orig_PixelBlit32Ato32, x._ZL18PixelBlit32Ato32_CRK11BlitContext];
const base = (x.__heap_base.value + 63) & ~63, u32 = new Uint32Array(x.memory.buffer), u8 = new Uint8Array(x.memory.buffer), R = (n) => Math.floor(Math.random() * n);
let bad = 0;
for (let c = 0; c < 20000 && !bad; c++) {
  const n = R(70), dst = base + 64 + 4 * R(200), src = base + 64 + 4 * R(200), kind = R(4), init = new Uint32Array(300);
  for (let i = 0; i < 300; i++) { const a = kind === 0 ? R(256) : [0, 255, R(256)][R(3)]; init[i] = kind === 3 && R(9) ? 0 : ((a << 24) | R(1 << 24)) >>> 0; }
  const out = fs_.map((f) => { u32.set(init, (base + 64) >> 2); u32[base >> 2] = dst; u32[(base >> 2) + 1] = src; u32[(base >> 2) + 2] = n; f(base); return u8.slice(base + 64, base + 64 + 1200); });
  if (Buffer.compare(Buffer.from(out[0]), Buffer.from(out[1]))) { console.log('DIFF', { c, n, dst, src, kind }); bad = 1; }
}
console.log(bad ? 'FAIL' : '20000 cases identical');
const n = 7000, s = base + 64, d = s + 4 * n; for (let i = 0; i < n; i++) u32[(s >> 2) + i] = (i % 1800) < 500 ? 0x80402010 : 0;
fs_.forEach((f, k) => { u32[base >> 2] = d; u32[(base >> 2) + 1] = s; u32[(base >> 2) + 2] = n; for (let r = 0; r < 2000; r++) f(base); const t = performance.now(); for (let r = 0; r < 3000; r++) f(base); console.log(['AIR', 'ours'][k], (performance.now() - t).toFixed(1), 'ms (3000 rows of 7000)'); });
process.exit(bad);
J

// Our SIMD rows (reflashed/plat/blendrgb.c, rasterrow.c) against AIR's own code, random pixels. The player must export both:
//   EXTRA_EXP="$(sed -n 's/^\/\/ exports: //p' tools/tests/blendrgb.js)" REARCHIVE=1 bash reflashed/player/build.sh $W && node tools/tests/blendrgb.js $W/pl/air_player.wasm
// A few differences of one level are expected in "0j" alone (rows that are not premultiplied: AIR's carry runs into the next channel).
// exports: --export=gUseNEON --export=air_orig_BlendRGB --export=air_blend_rgb --export=air_orig_CompositeRGB --export=air_composite_rgb --export=air_orig_CompositeSolid --export=air_composite_solid --export=air_orig_PixelBlit32Ato32 --export=_ZL18PixelBlit32Ato32_CRK11BlitContext --export=air_orig_GetBackground32 --export=_ZN7CRaster15GetBackground32EPS_iiP4RGBI --export=_ZN7CRaster13DrawRGBSlab32EPS_iiPK4RGBIb
const fs = require('fs');
const m = new WebAssembly.Module(fs.readFileSync(process.argv[2]));
const imp = {};
for (const i of WebAssembly.Module.imports(m)) {
  imp[i.module] ??= {};
  imp[i.module][i.name] =
    i.kind == 'function'
      ? () => 0
      : i.kind == 'tag'
        ? new WebAssembly.Tag({ parameters: ['i32'] })
        : i.kind == 'memory'
          ? new WebAssembly.Memory({ initial: 4000, maximum: 65536 })
          : i.kind == 'table'
            ? new WebAssembly.Table({ initial: 60000, element: 'anyfunc' })
            : new WebAssembly.Global({ value: 'i32', mutable: true }, 0);
}
const e = new WebAssembly.Instance(m, imp).exports,
  mem =
    e.memory ||
    Object.values(imp)
      .flatMap((o) => Object.values(o))
      .find((x) => x instanceof WebAssembly.Memory);
new Uint8Array(mem.buffer)[e.gUseNEON.value] = 1;
const base = mem.buffer.byteLength;
mem.grow(4);
const mem8 = new Uint8Array(mem.buffer),
  S = base,
  D1 = base + 16384,
  D2 = base + 32768,
  u = new Uint16Array(mem.buffer);
let seed = 1;
const rnd = (n) => {
  seed = (Math.imul(seed, 1103515245) + 12345) >>> 0;
  return (seed >>> 8) % n;
};
let bad = 0,
  cnt = 0;
const T = {};
for (const mode of [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14])
  for (let it = 0; it < 30000; it++) {
    const n = 1 + rnd(19),
      solid = rnd(4) == 0 ? 1 : 0,
      junk = rnd(10) == 0;
    for (let i = 0; i < n; i++)
      for (const b of [S, D1]) {
        const a = [255, 0, rnd(256), rnd(256)][rnd(4)];
        for (let k = 0; k < 3; k++)
          u[(b >> 1) + i * 4 + k] = junk
            ? rnd(256)
            : [a, 0, rnd(a + 1), rnd(a + 1), a >> 1, (a >> 1) + (a ? 1 : 0)][rnd(6)];
        u[(b >> 1) + i * 4 + 3] = a;
      }
    for (let i = 0; i < 4 * n; i++) u[(D2 >> 1) + i] = u[(D1 >> 1) + i];
    const s0 = Array.from(u.subarray(S >> 1, (S >> 1) + 4 * n)),
      d0 = Array.from(u.subarray(D1 >> 1, (D1 >> 1) + 4 * n));
    if (mode == 0 && !solid) {
      e.air_orig_CompositeRGB(S, D1, n);
      e.air_composite_rgb(S, D2, n);
    } else if (mode == 0) {
      e.air_orig_CompositeSolid(S, D1, n);
      e.air_composite_solid(S, D2, n);
    } else {
      e.air_orig_BlendRGB(S, D1, n, mode, solid, 0);
      e.air_blend_rgb(S, D2, n, mode, solid, 0);
    }
    cnt++;
    for (let i = 0; i < 4 * n; i++)
      if (u[(D1 >> 1) + i] != u[(D2 >> 1) + i]) {
        T[mode + (junk ? 'j' : '')] = (T[mode + (junk ? 'j' : '')] || 0) + 1;
        if (bad++ < 12)
          console.log(
            'mode',
            mode,
            'solid',
            solid,
            'junk',
            junk,
            'n',
            n,
            'i',
            i,
            's',
            s0.slice(solid ? 0 : i & ~3, (solid ? 0 : i & ~3) + 4),
            'd',
            d0.slice(i & ~3, (i & ~3) + 4),
            'want',
            u[(D1 >> 1) + i],
            'got',
            u[(D2 >> 1) + i],
          );
        break;
      }
  }
console.log(cnt, 'rows', bad, 'bad', T);
// rows: surface -> 16 bit, 16 bit -> surface, blit
bad = 0;
const v32 = new Uint32Array(mem.buffer),
  dv = new DataView(mem.buffer),
  C = base + 49152,
  B = base + 65536,
  eq = (n) => {
    for (let i = 0; i < n; i++) if (v32[(D1 >> 2) + i] != v32[(D2 >> 2) + i]) return i;
    return -1;
  };
const px = (junk) => {
  const a = [255, 0, rnd(256), rnd(256)][rnd(4)];
  return ((a << 24) | (junk ? rnd(1 << 24) : (rnd(a + 1) << 16) | (rnd(a + 1) << 8) | rnd(a + 1))) >>> 0;
};
const say = (w, n, i) => {
  if (bad++ < 12) console.log(w, n, i, v32[(D1 >> 2) + i].toString(16), v32[(D2 >> 2) + i].toString(16));
};
for (let it = 0; it < 60000; it++) {
  const n = 1 + rnd(23),
    k = it % 3,
    junk = rnd(4) == 0;
  for (let i = 0; i < 64; i++) {
    v32[(D1 >> 2) + i] = v32[(D2 >> 2) + i] = px(junk);
    v32[(S >> 2) + i] = px(junk);
  }
  if (k == 0) {
    const o = [e.air_orig_PixelBlit32Ato32, e._ZL18PixelBlit32Ato32_CRK11BlitContext];
    [D1, D2].forEach((D, j) => {
      v32[C >> 2] = D;
      v32[(C >> 2) + 1] = S;
      v32[(C >> 2) + 2] = n;
      o[j](C);
    });
    const i = eq(64);
    if (i >= 0) say('blit', n, i);
  } else if (k == 1) {
    const al = rnd(2),
      md = rnd(3),
      lim = rnd(40),
      off = rnd(4);
    v32[(C + 60) >> 2] = S;
    mem8[C + 225] = al;
    v32[(C + 240) >> 2] = md;
    v32[(C + 228) >> 2] = S;
    v32[(C + 236) >> 2] = 1;
    v32[(C + 244) >> 2] = lim * 4;
    v32[(C + 248) >> 2] = off;
    e.air_orig_GetBackground32(C, 1, 1 + n, D1);
    e._ZN7CRaster15GetBackground32EPS_iiP4RGBI(C, 1, 1 + n, D2);
    const i = eq(64);
    if (i >= 0) say('background', n, i);
  } else {
    for (let i = 0; i < 4 * n; i++) u[(S >> 1) + i] = rnd(256);
    v32[(C + 60) >> 2] = 0;
    const op = rnd(2);
    for (let i = 0; i < n; i++) 0;
    [D1, D2].forEach((D, j) => {
      v32[(C + 60) >> 2] = D;
      v32[(C + 248) >> 2] = 1;
      v32[(C + 120 - 16) >> 2] = 0;
      if (j) e._ZN7CRaster13DrawRGBSlab32EPS_iiPK4RGBIb(C, 1, 1 + n, S, op);
      else {
        for (let i = 0; i < n; i++)
          v32[(D >> 2) + 2 + i] =
            (u[(S >> 1) + 4 * i] |
              (u[(S >> 1) + 4 * i + 1] << 8) |
              (u[(S >> 1) + 4 * i + 2] << 16) |
              ((op ? 255 : u[(S >> 1) + 4 * i + 3]) << 24)) >>>
            0;
      }
    });
    const i = eq(64);
    if (i >= 0) say('draw', n, i);
  }
}
console.log('row copies', bad, 'bad');
// speed
for (const [f, g, m] of [
  ['air_orig_BlendRGB', 'air_blend_rgb', 3],
  ['air_orig_BlendRGB', 'air_blend_rgb', 3],
  ['air_orig_BlendRGB', 'air_blend_rgb', 4],
  ['air_orig_BlendRGB', 'air_blend_rgb', 13],
  ['air_orig_BlendRGB', 'air_blend_rgb', 7],
  ['air_orig_CompositeRGB', 'air_composite_rgb', 0],
])
  for (const h of [f, g]) {
    for (let i = 0; i < 256; i++)
      for (const b of [S, D1]) {
        const a = [255, 0, rnd(256)][rnd(3)];
        for (let k = 0; k < 3; k++) u[(b >> 1) + i * 4 + k] = rnd(a + 1);
        u[(b >> 1) + i * 4 + 3] = a;
      }
    const t = performance.now();
    for (let i = 0; i < 40000; i++) e[h](S, D1, 256, m, 0, 0);
    console.log(h, m, (((performance.now() - t) * 1e6) / 40000 / 256).toFixed(2), 'ns/px');
  }

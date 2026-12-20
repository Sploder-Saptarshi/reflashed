// node tests/run.mjs <test.wasm> <export>: run an Objective-C test linked with the runtime and framework
import fs from 'fs';
const [file, entry = 'test_main'] = process.argv.slice(2);
let mem;
const str = (p) => { if (!p) return '(null)'; const b = new Uint8Array(mem.buffer); let e = p; while (b[e]) e++; return new TextDecoder().decode(b.subarray(p, e)); };
const t0 = performance.now();
const env = {
  host_log: (p, n) => console.log(new TextDecoder().decode(new Uint8Array(mem.buffer, p, n))),
  host_write: (fd, p, n) => process.stdout.write(new TextDecoder().decode(new Uint8Array(mem.buffer, p, n))),
  host_objc_unimpl: (c, w) => console.log(`[unimpl] ${str(c)} ${str(w)}`),
  host_objc_unrecognized: (c, s, meta) => { console.log(`[unrecognized] ${meta ? '+' : '-'}[${str(c)} ${str(s)}]`); throw new Error('unrecognized selector'); },
  host_objc_mutation: () => { throw new Error('collection mutated while enumerated'); },
  host_now: () => performance.now() - t0, host_date: () => Date.now(), host_wake_at: () => {},
  host_abort: (c) => { throw new Error('abort ' + c); },
};
for (const f of ['sin', 'cos', 'tan', 'asin', 'acos', 'atan', 'exp', 'log']) env['m_' + f] = Math[f];
env.m_atan2 = Math.atan2; env.m_pow = Math.pow; env.m_fmod = (a, b) => a % b;
const mod = new WebAssembly.Module(fs.readFileSync(file));
const imports = { env: new Proxy(env, { get: (o, k) => o[k] || ((...a) => { throw new Error('missing import ' + String(k)); }) }) };
for (const i of WebAssembly.Module.imports(mod)) if (i.module !== 'env') imports[i.module] = imports[i.module] || {};
const inst = new WebAssembly.Instance(mod, imports);
mem = inst.exports.memory;
inst.exports.__wasm_call_ctors();
console.log('result', inst.exports[entry]());

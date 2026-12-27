// The player's own log, clock and errors.

import type { HostContext, HostImports } from '../context';

/** A dialog answered faster than this was never shown: no visitor is that quick. */
const NO_DIALOG_MS = 50;

const STUCK_SCRIPT =
  'A script in this movie is causing Reflashed to run slowly. If it continues to run, your computer may become ' +
  'unresponsive. Do you want to abort the script?';

export function createRuntime(
  { memory, options, log, startedAt }: HostContext,
  stats: () => { log?: string[] },
) {
  const strictUtf8 = new TextDecoder('utf-8', { fatal: true });
  /** How often each function has been traced (options.trace). */
  const traced = new Map<string, number>();

  const imports: HostImports = {
    host_log: (at: number, length: number) => log('[NSLog] ' + memory.text(at, length)),

    // stdout and stderr: trace(). SWF 5 traces bytes of the system code page
    host_write: (_file: number, at: number, length: number) => {
      const bytes = memory.copy(at, length);
      let text;
      try {
        text = strictUtf8.decode(bytes);
      } catch {
        text = new TextDecoder('windows-1252').decode(bytes);
      }

      log(text);
    },

    host_trace: (at: number) => {
      const name = memory.string(at);
      const count = (traced.get(name) ?? 0) + 1;
      traced.set(name, count);
      if (count <= (options.traceN || 3)) {
        log('[fn] ' + name);
        stats().log?.push('[fn] ' + name);
      }
    },

    host_now: () => performance.now() - startedAt,
    host_date: () => Date.now(),

    host_abort: (code: number) => {
      throw new Error('abort ' + code);
    },
    host_objc_unimpl: (cls: number, what: number) =>
      log(`[unimpl] ${memory.string(cls)} ${memory.string(what)}`),
    host_objc_unrecognized: (cls: number, selector: number, isMeta: number) => {
      const method = `${isMeta ? '+' : '-'}[${memory.string(cls)} ${memory.string(selector)}]`;
      log('[unrecognized] ' + method);
      throw new Error('unrecognized selector ' + method);
    },
    host_objc_mutation: () => {
      throw new Error('collection mutated while enumerated');
    },

    // AVM1's question about a script that runs for 15 seconds
    host_kill_script: () => {
      if (options.scriptStuck) {
        return Number(options.scriptStuck());
      }

      if (typeof confirm !== 'function') {
        return 1;
      }

      // A frame that may not show dialogs answers "no" at once: end the script then, for nothing else would
      const askedAt = performance.now();
      return confirm(STUCK_SCRIPT) || performance.now() - askedAt < NO_DIALOG_MS ? 1 : 0;
    },

    host_random: (at: number, length: number) => {
      memory.write(at, crypto.getRandomValues(new Uint8Array(length)));
    },
    host_parse_float: (at: number) =>
      Number(
        memory
          .string(at)
          .replace(/^\s*\+/, '')
          .replace(/^(-?)inf(inity)?$/i, '$1Infinity')
          .replace(/^-?nan.*$/i, 'NaN'),
      ),

    m_sin: Math.sin,
    m_cos: Math.cos,
    m_tan: Math.tan,
    m_asin: Math.asin,
    m_acos: Math.acos,
    m_atan: Math.atan,
    m_atan2: Math.atan2,
    m_exp: Math.exp,
    m_log: Math.log,
    m_pow: Math.pow,
    m_fmod: (a: number, b: number) => a % b,
  };

  return { imports };
}

/** Functions the player imports and nobody provides: they throw when called. */
export function missingImports({ log }: HostContext, imports: HostImports): HostImports {
  return new Proxy(imports, {
    get: (known, name: string) =>
      (known[name] ??= (...args: number[]) => {
        log(`[missing] ${name}(${args.join(', ')})`);
        throw new Error('missing ' + name);
      }),
  });
}

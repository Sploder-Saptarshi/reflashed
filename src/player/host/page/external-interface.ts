// ExternalInterface (platform/page/external_interface.c): the movie calls the page's functions, and adds its own to the
// player's element.

import { CALL_ERROR } from '../../../common/flash-types';
import { encodeText } from '../../../common/wasm-memory';
import { errorMessage, type HostContext, type HostImports } from '../context';
import { escapeXml, fromFlashXml, parseFlashXml, toFlashXml } from './flash-xml';

const NOTHING = '<undefined/>';
/** reflashed_ei_callin's answer when ActionScript threw an error. */
const FAILED = -1;
const FUNCTION_PATH = /^[A-Za-z_$][\w$]*(\.[A-Za-z_$][\w$]*)*$/;

/** What callbacks are added to: <reflashed-player>, or an object of the page. */
type CallbackTarget = Partial<EventTarget> & {
  [name: string]: unknown;
  /** The names of the movie's callbacks. */
  __eiCbs?: Set<string> | null;
};

/** Runs code as a script of the page's: in the global scope. */
const evaluate = (code: string): unknown => (0, eval)(code);

export function createExternalInterface({ memory, options, log }: HostContext) {
  const target = options.eiTarget as CallbackTarget | undefined;
  /** The functions put on the target, by name. */
  const added = new Map<string, unknown>();
  /** The last call's result, until the player reads it. */
  let result = '';

  /** The function a call names: a path from the window, or any expression, as in the browser. */
  const findFunction = (name: string): { self: unknown; callee: unknown } => {
    const page = (options.eiWindow ?? globalThis) as unknown;
    if (!FUNCTION_PATH.test(name)) {
      return { self: page, callee: evaluate(`(${name})`) };
    }

    let self = page;
    let callee = page;
    for (const part of name.split('.')) {
      self = callee;
      callee = (callee as Record<string, unknown> | null | undefined)?.[part];
    }

    return { self, callee };
  };

  const callPage = (xml: string): string => {
    try {
      const invoke = parseFlashXml(xml);
      if (invoke?.tag !== 'invoke') {
        return NOTHING;
      }

      const list = invoke.children.find((child) => child.tag === 'arguments')?.children ?? [];
      const { self, callee } = findFunction(invoke.attributes.name ?? '');

      return typeof callee === 'function' ? toFlashXml(callee.apply(self, list.map(fromFlashXml))) : NOTHING;
    } catch (e) {
      log('[ExternalInterface] ' + errorMessage(e));
      return NOTHING;
    }
  };

  /** Passes a request to the movie. The answer is undefined if there is no such callback. */
  const callIn = (xml: string): string | typeof FAILED | undefined => {
    const answer: number = memory.withString(xml, (at) => memory.exports.reflashed_ei_callin(at));
    if (answer === FAILED) {
      return FAILED;
    }

    return answer ? memory.string(answer) : undefined;
  };

  const callMovie = (name: string, args: unknown[]): unknown => {
    const values = args.map((arg) => toFlashXml(arg)).join('');
    const answer = callIn(
      `<invoke name="${escapeXml(name)}" returntype="xml"><arguments>${values}</arguments></invoke>`,
    );
    if (answer === FAILED) {
      throw new Error(CALL_ERROR);
    }

    return answer === undefined ? undefined : fromFlashXml(parseFlashXml(answer));
  };

  /** The plug-in's CallFunction(): the answer is a JavaScript expression or XML, as the request's returntype says. */
  const callFunction = (xml: string): string | undefined => {
    const answer = callIn(xml);
    return answer === FAILED ? undefined : answer;
  };

  const addCallback = (name: string) => {
    if (!target) {
      return;
    }

    (target.__eiCbs ??= new Set()).add(name);
    target.dispatchEvent?.(new CustomEvent('reflashed-callback', { detail: { name } }));

    const callback = (...args: unknown[]) => callMovie(name, args);
    // not by assignment: the element may have a property of that name that cannot be set, such as isPlaying
    Object.defineProperty(target, name, {
      value: callback,
      configurable: true,
      enumerable: true,
      writable: true,
    });
    added.set(name, callback);
  };

  const setResult = (text: string): number => {
    result = text;
    return encodeText(text).length;
  };

  const imports: HostImports = {
    host_ei_callout: (at: number, length: number) => setResult(callPage(memory.text(at, length))),

    // JavaScript the player itself runs, such as ExternalInterface.objectID's
    host_ei_eval: (at: number, length: number) => {
      try {
        return setResult(String(evaluate(memory.text(at, length)) ?? ''));
      } catch {
        return setResult('');
      }
    },

    host_ei_result: (at: number, size: number) => memory.write(at, encodeText(result).subarray(0, size)),

    host_ei_object_id: (at: number, size: number) => {
      const id = options.objectId ?? options.canvas.id;
      if (!id) {
        return 0;
      }

      memory.writeString(at, size, id);
      return Math.min(encodeText(id).length, size - 1);
    },

    host_ei_add_callback: (at: number, length: number) => addCallback(memory.text(at, length)),
  };

  /** Takes the movie's callbacks off again. */
  const close = () => {
    if (!target || !added.size) {
      return;
    }

    for (const [name, callback] of added) {
      if (target[name] === callback) {
        delete target[name];
      }
    }

    target.__eiCbs = null;
    added.clear();
  };

  return { imports, callFunction, close };
}

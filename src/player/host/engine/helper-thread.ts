// What a helper thread runs (helpers.ts). It is sent to the worker as text, so it may use nothing from outside itself.

export interface Start {
  module: WebAssembly.Module;
  memory: WebAssembly.Memory;
  /** The end of its stack, which grows down. */
  stack: number;
  /** Functions the module imports. */
  names: string[];
}

export function helper() {
  const run = async ({ module, memory, stack, names }: Start) => {
    const missing = (name: string) => () => {
      throw new Error(name + ' in a helper thread');
    };

    const env: Record<string, unknown> = { memory };
    for (const name of names) {
      env[name] = /^m_/.test(name)
        ? (Math as unknown as Record<string, unknown>)[name.slice(2)]
        : missing(name);
    }

    env.m_fmod = (a: number, b: number) => a % b;

    const { exports } = await WebAssembly.instantiate(module, { env } as WebAssembly.Imports);
    const { __stack_pointer, reflashed_helper_main, reflashed_helper_failed } = exports as unknown as {
      __stack_pointer: WebAssembly.Global;
      reflashed_helper_main(): void;
      reflashed_helper_failed(): void;
    };

    __stack_pointer.value = stack;
    try {
      reflashed_helper_main();
    } catch (e) {
      __stack_pointer.value = stack;
      reflashed_helper_failed();
      throw e;
    }
  };

  onmessage = ({ data }: MessageEvent<Start>) => {
    run(data).catch((e: Error) => postMessage(e.stack ?? String(e)));
  };
}

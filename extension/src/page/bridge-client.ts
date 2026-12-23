// Questions to bridge.ts, which has the extension's rights: channel.ts.

import {
  type Answer,
  answerEvent,
  HELLO,
  HI,
  type InstantQuestions,
  type Question,
  questionEvent,
  type Questions,
} from '../channel';

// the page may replace any of these later
const listen = document.addEventListener.bind(document);
const unlisten = document.removeEventListener.bind(document);
const dispatch = document.dispatchEvent.bind(document);
const NativeCustomEvent = CustomEvent;

type Argument<F> = F extends (q: infer Q) => unknown ? Q : never;
interface Waiting {
  resolve(value: unknown): void;
  reject(error: Error): void;
}

let channel: string | null = null;
let lastId = 0;
const waiting = new Map<number, Waiting>();

/** Resolves once the bridge has said the channel's name. */
export const connected = new Promise<void>((resolve) => {
  const onHi = (e: Event) => {
    const name = (e as CustomEvent<unknown>).detail;
    if (typeof name !== 'string') {
      return;
    }

    channel = name;
    unlisten(HI, onHi);
    listen(answerEvent(name), onAnswer);
    resolve();
  };

  listen(HI, onHi);
  dispatch(new NativeCustomEvent(HELLO));
});

function onAnswer(e: Event): void {
  const answer = (e as CustomEvent<Answer | null>).detail;
  const asker = answer && waiting.get(answer.id);
  if (!asker) {
    return;
  }

  waiting.delete(answer.id);
  if (answer.error !== undefined) {
    asker.reject(new Error(answer.error));
  } else {
    asker.resolve(answer.value);
  }
}

const send = (question: Question) =>
  dispatch(new NativeCustomEvent(questionEvent(channel!), { detail: question }));

export async function ask<K extends keyof Questions>(
  op: K,
  question = {} as Argument<Questions[K]>,
): Promise<Awaited<ReturnType<Questions[K]>>> {
  await connected;
  return new Promise<never>((resolve, reject) => {
    const id = ++lastId;
    waiting.set(id, { resolve: resolve as Waiting['resolve'], reject });
    send({ ...question, op, id });
  });
}

/** The same with the answer at once. */
export function askNow<K extends keyof InstantQuestions>(
  op: K,
  question: Argument<InstantQuestions[K]>,
): ReturnType<InstantQuestions[K]> {
  const id = ++lastId;
  let value: unknown;
  let error: Error | null = new Error('the extension does not answer');
  waiting.set(id, {
    resolve(answer) {
      value = answer;
      error = null;
    },
    reject(e) {
      error = e;
    },
  });
  send({ ...question, op, id, instant: true });
  waiting.delete(id);
  if (error) {
    throw error;
  }

  return value as ReturnType<InstantQuestions[K]>;
}

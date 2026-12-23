// The side of channel.ts that has rights and answers: the extension's content script, or a userscript.

import {
  type Answer,
  answerEvent,
  HELLO,
  HI,
  type InstantQuestions,
  type Question,
  questionEvent,
  type Questions,
} from './channel';
import { errorText } from './messages';

/** Firefox only, where the page is another world: gives it an object it may read. */
declare function cloneInto<T>(value: T, target: Window): T;
const share = <T>(value: T): T => (typeof cloneInto === 'function' ? cloneInto(value, window) : value);

const randomName = () =>
  'rf' +
  [...crypto.getRandomValues(new Uint8Array(16))].map((byte) => byte.toString(16).padStart(2, '0')).join('');

/** Answers page.ts from now on, and tells it the channel's name. */
export function answerQuestions(answers: Questions, instantAnswers: InstantQuestions): void {
  const channel = randomName();
  const answer = (detail: Answer) =>
    document.dispatchEvent(new CustomEvent(answerEvent(channel), { detail: share(detail) }));

  document.addEventListener(questionEvent(channel), async (e) => {
    const question = (e as CustomEvent<Question | null>).detail;
    if (!question) {
      return;
    }

    const { id, op } = question;
    try {
      if (question.instant) {
        // before the first await: page.ts reads the answer as soon as its dispatchEvent() returns
        answer({ id, value: instantAnswers[op as keyof InstantQuestions](question as never) });
      } else {
        answer({ id, value: await answers[op as keyof Questions](question as never) });
      }
    } catch (error) {
      answer({ id, error: errorText(error) });
    }
  });

  const sayHi = () => document.dispatchEvent(new CustomEvent(HI, { detail: channel }));
  document.addEventListener(HELLO, sayHi, { once: true });
  sayHi();
}

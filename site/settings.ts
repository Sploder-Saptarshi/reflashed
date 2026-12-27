// settings.html: the userscript's settings, with the page of the extension's options. The userscript on this page keeps
// them (userscript/settings.ts).

import { byId } from '../src/options-page/dom';
import { showOptionsPage } from '../src/options-page/options-page';
import { useStore } from '../src/options-page/settings';
import { type Ask, ASK, type Tell, TELL } from '../src/options-page/settings-events';

/** Greasemonkey puts its scripts in late, and answers later. */
const ANSWERS_WITHIN_MS = 3000;
let asked = 0;

function ask(changes?: Ask['changes']): Promise<Tell> {
  return new Promise((resolve, reject) => {
    const id = ++asked;
    const hear = (e: Event) => {
      const tell = JSON.parse((e as CustomEvent<string>).detail) as Tell;
      if (tell.id === id) {
        clearInterval(again);
        document.removeEventListener(TELL, hear);
        resolve(tell);
      }
    };
    const send = () =>
      document.dispatchEvent(new CustomEvent(ASK, { detail: JSON.stringify({ id, changes }) }));
    const start = performance.now();
    const again = setInterval(() => {
      if (performance.now() - start < ANSWERS_WITHIN_MS) {
        send();
      } else {
        clearInterval(again);
        reject(new Error('no userscript'));
      }
    }, 200);

    document.addEventListener(TELL, hear);
    send();
  });
}

useStore({ get: async () => (await ask()).settings, save: (changes) => ask(changes) });

ask().then(
  async ({ switches }) => {
    if (!switches) {
      document.querySelectorAll('[data-needs="switches"]').forEach((element) => element.remove());
    }

    await showOptionsPage('userscript');
    document.body.dataset.ready = '';
  },
  () => {
    void showOptionsPage('userscript');
    byId('missing').hidden = false;
    document
      .querySelector('main')!
      .querySelectorAll('input, select')
      .forEach((field) => {
        (field as HTMLInputElement).disabled = true;
      });
  },
);

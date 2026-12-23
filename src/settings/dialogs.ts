// Plain windows in place of Flash Player's Settings panel, for a player without the settings movie.

import type { FlashPlayer } from '../player/options';
import { build, fillSelect, initTabs } from '../windows/controls';
import { changeDomainSettings, domainSettings, Limit } from './record';
import { close, movieUrl, type Owner, type Question, showDialog, tellPrivacyChanged } from './shown';
import { clear, forgetSessionAnswers, formatBytes, hostOf, isSecure, rememberedAnswer, used } from './site';

const TITLE = 'Reflashed Settings';
const WIDTH = 340;

/** The list of klimit values. */
const LIMITS: [label: string, limit: number][] = [
  ['None', Limit.Denied],
  ['10 KB', 10],
  ['100 KB', 100],
  ['1 MB', 1000],
  ['10 MB', 10000],
  ['Unlimited', Limit.Unlimited],
];

const SETTINGS = `<menu role="tablist" aria-label="Flash Player Settings">
<button role="tab" aria-controls="fs-privacy">Privacy</button>
<button role="tab" aria-controls="fs-storage">Local Storage</button>
</menu>
<article role="tabpanel" id="fs-privacy">
<p>Allow <b class="fs-host"></b> to use your camera and microphone?</p>
<div class="group">
<div><input type="radio" id="fs-p-ask" name="fs-p" value="ask"><label for="fs-p-ask">Ask me when a movie wants them</label></div>
<div><input type="radio" id="fs-p-allow" name="fs-p" value="allow"><label for="fs-p-allow">Allow</label></div>
<div><input type="radio" id="fs-p-deny" name="fs-p" value="deny"><label for="fs-p-deny">Deny</label></div>
</div>
</article>
<article role="tabpanel" id="fs-storage" hidden>
<p>Local storage for <b class="fs-host"></b></p>
<p>Currently used: <span class="fs-used"></span></p>
<div class="field-row"><label for="fs-limit">Limit:</label><select id="fs-limit"></select></div>
<p><button type="button" class="fs-del">Delete stored data</button></p>
</article>
<section class="buttons"><button type="button" class="fs-ok">Close</button></section>`;

const ANSWER_BUTTONS = `<section class="buttons">
<button type="button" class="fs-allow">Allow</button>
<button type="button" class="fs-deny">Deny</button>
</section>`;

const STORAGE_QUESTION = `<p><b class="fs-host"></b> is requesting permission to store information on your computer.</p>
<p>Requested: up to <span class="fs-need"></span><br>Currently used: <span class="fs-used"></span></p>
${ANSWER_BUTTONS}`;

const PRIVACY_QUESTION = `<p><b class="fs-host"></b> is requesting access to your camera and microphone. If you click Allow, you may be recorded.</p>
${ANSWER_BUTTONS}`;

function setText(content: HTMLElement, selector: string, text: string): void {
  content.querySelectorAll(selector).forEach((element) => {
    element.textContent = text;
  });
}

export function openSettings(player: Owner, tab?: 'storage'): void {
  const url = movieUrl(player);
  const host = hostOf(url);
  const secure = isSecure(url);
  const content = build(SETTINGS);
  const find = <T extends HTMLElement>(selector: string) => content.querySelector<T>(selector)!;

  const showUsed = () => {
    const [bytes, files] = used(host);
    const count = files ? ` in ${files} file${files > 1 ? 's' : ''}` : '';
    setText(content, '.fs-used', formatBytes(bytes) + count);
  };

  setText(content, '.fs-host', host);
  showUsed();

  const { klimit } = domainSettings(host);
  fillSelect(
    find('#fs-limit'),
    LIMITS.map(([label]) => label),
    LIMITS.findIndex(([, limit]) => limit === klimit),
    (index) => {
      changeDomainSettings(host, { klimit: LIMITS[index][1] });
      if (player?.host && !player.stopped) {
        // deletes what is above the limit
        player.host.commands.run('storage', 1);
      }

      showUsed();
    },
  );

  find('.fs-del').addEventListener('click', () => {
    clear(host);
    showUsed();
  });

  find<HTMLInputElement>('#fs-p-' + rememberedAnswer(host, secure)).checked = true;
  content.querySelectorAll<HTMLInputElement>('input[name=fs-p]').forEach((choice) =>
    choice.addEventListener('change', () => {
      const always = choice.value !== 'ask';
      const allow = choice.value === 'allow';
      changeDomainSettings(host, secure ? { alwaysSecure: always, allowSecure: allow } : { always, allow });
      forgetSessionAnswers(host);
      tellPrivacyChanged(player);
    }),
  );

  find('.fs-ok').addEventListener('click', close);
  initTabs(content, tab === 'storage' ? 1 : 0);
  showDialog(player, { title: TITLE, content, width: WIDTH });
}

function ask(player: FlashPlayer, content: HTMLElement, question: Question, onAllow?: () => void): void {
  setText(content, '.fs-host', hostOf(movieUrl(player)));
  content.querySelector('.fs-allow')!.addEventListener('click', () => {
    onAllow?.();
    question.answer(true);
    close();
  });
  // no answer is a no
  content.querySelector('.fs-deny')!.addEventListener('click', close);
  showDialog(player, { title: TITLE, content, width: WIDTH }, question);
}

export function askForStorage(
  player: FlashPlayer,
  sizes: { need: number; used: number },
  question: Question,
): void {
  const content = build(STORAGE_QUESTION);
  setText(content, '.fs-need', formatBytes(sizes.need));
  setText(content, '.fs-used', formatBytes(sizes.used));
  ask(player, content, question, () =>
    changeDomainSettings(hostOf(movieUrl(player)), { klimit: Limit.Unlimited }),
  );
}

export const askForDevices = (player: FlashPlayer, question: Question) =>
  ask(player, build(PRIVACY_QUESTION), question);

// Flash Player's About box: the dialog of its Windows projector (333 x 72 dialog units of MS Sans Serif 8, so 1.5 x 1.625
// pixels each), whose controls keep the classic look. Then the credits and Adobe's text; the first line's tooltip says what
// this player is made of.

import { build } from '../windows/controls';
import icon from './icon.svg';
import { close, type Owner, showDialog } from './shown';

/** Where the long line ends in Flash Player's box: left of the button's edge. */
const LINE_WIDTH = 428;

const CONTENT = `${icon}
<p class="fs-name">Reflashed</p>
<p class="site"><a class="fs-link" href="https://reflashed.pages.dev/" target="_blank" rel="noopener">reflashed.pages.dev</a></p>
<p class="fs-by">Created by logicLayer, with icon and interface design by Lily (ZesCrew2).</p>
<p class="fs-by thanks">Special thanks to djaye for valuable insight.</p>
<p class="fs-tm"><span>Copyright 1996-2020 Adobe.&nbsp; All Rights Reserved. Adobe and Flash are either trademarks or</span><br>registered trademarks in the United States and/or other countries.</p>
<button type="button" class="fs-ok classic">OK</button>`;

function describePlayer(player: Owner): string {
  const methods = player?.host?.jitStats.n;
  return [
    "Reflashed: Adobe AIR 32's runtime with Flash Player 35's ActionScript 1 and 2 engine, compiled to WebAssembly.",
    `ActionScript 3 JIT: ${methods ? `on, ${methods} methods compiled` : 'off'}`,
    'Fonts: Liberation 2.1.5 (SIL Open Font License 1.1). Menus: 7.css (MIT).',
  ].join('\n');
}

export function openAbout(player: Owner): void {
  const content = build(CONTENT, 'about');
  const button = content.querySelector<HTMLElement>('.fs-ok')!;

  content.querySelector<HTMLElement>('.fs-name')!.title = describePlayer(player);
  button.addEventListener('click', close);
  // :active is only for the mouse
  for (const type of ['keydown', 'keyup', 'blur']) {
    button.addEventListener(type, (e) =>
      button.classList.toggle('down', type === 'keydown' && (e as KeyboardEvent).key === ' '),
    );
  }

  const window = showDialog(player, { title: 'Reflashed', content, className: 'about-window' });

  // what stands in for MS Sans Serif is wider
  const line = content.querySelector<HTMLElement>('.fs-tm span')!;
  const excess = line.offsetWidth - LINE_WIDTH;
  if (excess > 0) {
    const letterSpacing = -excess / line.textContent.length + 'px';
    content.querySelectorAll('p').forEach((text) => {
      text.style.letterSpacing = letterSpacing;
    });
  }

  window.center();
  button.focus({ preventScroll: true });
}

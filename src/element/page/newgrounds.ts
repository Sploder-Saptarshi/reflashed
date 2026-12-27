// Newgrounds' games that its own page does not run in a browser. It offers them to the Newgrounds Player, a program for
// Windows, by a link `newgroundsplayer:<id>` or `newgroundsplayer:<id>_<key>_1`, and on other systems says that they
// cannot run. The program asks /portal/swf-player-meta/ for the movie, and so do we: the answer's movie goes where the
// notice was, as an <embed>.

import { FLASH_MIME } from '../../common/flash-types';
import { logError } from '../options/config';

/** The page's box for the game. */
const BOX = '#embed_sizer';

const LINK = 'a[href^="newgroundsplayer:"]';

/** Either notice: the link for the Player, or "cannot run on this device". */
export const NEWGROUNDS_NOTICE = `${LINK},.flash-unsupported`;

export const onNewgrounds = /^(?:www\.)?newgrounds\.com$/.test(location.hostname);

/** What the Player is told, as far as we use it. */
interface PlayerMeta {
  swf?: string;
  width?: string | number;
  height?: string | number;
  flashVars?: string;
}

/** The box's game: `<id>` or `<id>_<key>`, from the link, or from the page's address where there is none. */
function gameOf(box: Element): string | null {
  const link = box.querySelector(LINK);
  if (link) {
    const address = link.getAttribute('href') ?? '';
    const [, id, key] = /^newgroundsplayer:(\d+)(?:_([^_]*)_1)?$/.exec(address) ?? [];
    return id ? id + (key ? '_' + key : '') : null;
  }

  return box.querySelector('.flash-unsupported')
    ? (/^\/portal\/view\/(\d+)/.exec(location.pathname)?.[1] ?? null)
    : null;
}

const asked = new WeakSet<Node>();

async function putMovie(box: Element, game: string, notice: Node): Promise<void> {
  const response = await fetch(new URL('/portal/swf-player-meta/' + game, location.href).href);
  if (!response.ok) {
    throw new Error(`Newgrounds answered ${response.status} for game ${game}`);
  }

  const meta = (await response.json()) as PlayerMeta;
  // the page may have put something else there meanwhile
  if (!meta.swf || notice.parentNode !== box) {
    return;
  }

  const swf = new URL(meta.swf, location.href);
  const movie = document.createElement('embed');
  // the page's Fullscreen button asks for this one
  movie.id = 'game_drop';
  movie.setAttribute('type', FLASH_MIME);
  movie.setAttribute('src', swf.href);
  // the Player has no page: a movie's own files are next to it
  movie.setAttribute('base', new URL('.', swf).href);
  for (const name of ['width', 'height'] as const) {
    if (Number(meta[name]) > 0) {
      movie.setAttribute(name, String(meta[name]));
    }
  }

  if (meta.flashVars) {
    movie.setAttribute('flashvars', meta.flashVars);
  }

  box.replaceChildren(movie);
}

/** Puts the game where the page's notice is, if there is one. The <embed> is then found as any other. */
export function takeNewgrounds(): void {
  const box = document.querySelector(BOX);
  // the notice as a whole: a child of the box
  const notice =
    box && [...box.children].find((child) => child.matches(NEWGROUNDS_NOTICE) || child.querySelector(LINK));
  if (!box || !notice || asked.has(notice)) {
    return;
  }

  const game = gameOf(box);
  if (game) {
    asked.add(notice);
    putMovie(box, game, notice).catch(logError);
  }
}

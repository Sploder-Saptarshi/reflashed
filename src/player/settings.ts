// @ts-nocheck
// Flash Player's Settings panel and About box for the AIR-based player, drawn with the vendored 7.css like
// the context menu (web/ctxmenu.js). Settings are kept in localStorage per site (the page's origin), as
// Flash Player keeps them per domain: as Flash Player's SettingsManager does, in one record:
// player its "settings" SharedObject: panel (the tab last shown), gain, echosuppression, safefullscreen,
// ...
// domains[host] its "<domain>/settings" one, for the host of the movie's URL: klimit (local storage in KB,
// 100 unless
// the user chose: -2 no limit, -1 denied), allow / allowSecure (camera and microphone; Secure for https
//                 movies), always / alwaysSecure ("Remember": without it Flash Player asks each time)
//   opts          what Global Settings chose on this site (openGlobal below), before the page's own options
// A flush() that needs more than klimit asks the user (requestStorage: the settings movie's storage
// request). window.FlashSettings = { open(player, panel), show(player, panel), about(player), get(),
// limitBytes(url), privacy(url),
//   playerSetting(name), requestStorage(player, req), requestPrivacy(player, answer) }

import { layer } from '../menu/layer';
import { start } from './player';

const KEY = 'reflashed.settings:' + location.origin;

// the HTML dialog's list: klimit values
const LIMITS = [
  ['None', -1],
  ['10 KB', 10],
  ['100 KB', 100],
  ['1 MB', 1000],
  ['10 MB', 10000],
  ['Unlimited', -2],
];

const ls = () => {
  try {
    return window.localStorage;
  } catch (e) {
    return null;
  }
};

// Flash Player's defaults: 100 KB, microphone gain 50
const DOM = { klimit: 100 };
const PLAYER = { gain: 50 };

function get() {
  let s;
  try {
    s = JSON.parse((ls() && ls().getItem(KEY)) || '{}');
  } catch (e) {
    s = {};
  }

  s.player = s.player || {};
  s.domains = s.domains || {};
  return s;
}

function set(s) {
  try {
    ls().setItem(KEY, JSON.stringify(s));
  } catch (e) {
    /* private browsing */
  }
}

const hostOf = (u) => {
  try {
    return new URL(u, location.href).hostname || 'localhost';
  } catch (e) {
    return location.hostname || 'localhost';
  }
};

const isSecure = (u) => {
  try {
    return new URL(u, location.href).protocol === 'https:';
  } catch (e) {
    return false;
  }
};

const domain = (host) => Object.assign({}, DOM, get().domains[host]);

const setDomain = (host, v) => {
  const c = get();
  c.domains[host] = Object.assign({}, c.domains[host], v);
  set(c);
};

const setPlayer = (v) => {
  const c = get();
  Object.assign(c.player, v);
  set(c);
};

const playerSetting = (k) => Object.assign({}, PLAYER, get().player)[k];

// SettingsManager::GetDiskUsageLimit in bytes: -1 for no limit, 0 when the user denied storage
const limitBytes = (url) => {
  const k = domain(hostOf(url || location.href)).klimit;
  return k === -2 ? -1 : k > 0 ? k * 1024 : 0;
};

// camera and microphone, SettingsManager::DoPrivacyStatus: a remembered answer, else what the user chose
// in the panel since the page opened, else ask
const session = {};

function privacy(url) {
  const u = url || location.href;
  const h = hostOf(u);
  const d = domain(h);
  const s = isSecure(u) ? 'Secure' : '';

  return d['always' + s] ? (d['allow' + s] ? 'allow' : 'deny') : session[h + s] || 'ask';
}

// what a site's SharedObjects take: airhost.js keeps them as
// "reflashed:so:/Documents/#SharedObjects/<random>/<site>/..." (base64, counted as stored: / 4 * 3);
// Flash Player names a site's folder after its host (#localhost for localhost)
const isSite = (k, host) =>
  k.startsWith('reflashed:so:') && (k.includes('/' + host + '/') || k.includes('/#' + host + '/'));

function used(host) {
  const s = ls();
  let n = 0;
  let files = 0;
  if (!s) {
    return [0, 0];
  }

  for (let i = 0; i < s.length; i++) {
    const k = s.key(i);
    if (k && isSite(k, host) && k.endsWith('.sol')) {
      n += ((s.getItem(k) || '').length * 3) / 4;
      files++;
    }
  }

  return [n, files];
}

function clear(host) {
  const s = ls();
  if (!s) {
    return;
  }

  const ks = [];
  for (let i = 0; i < s.length; i++) {
    const k = s.key(i);
    if (k && isSite(k, host)) {
      ks.push(k);
    }
  }

  ks.forEach((k) => s.removeItem(k));
}

const kb = (n) => (n < 1024 ? n.toFixed(0) + ' bytes' : (n / 1024).toFixed(n < 10240 ? 1 : 0) + ' KB');

let open_ = null;

function close() {
  if (open_) {
    open_.remove();
    open_ = null;
  }
}

// Windows 7's window animations, measured frame by frame from a recording: [ms, opacity, scale,
// perspective (1/px), y]. The window comes up tilted and a little small, and tilts the other way as it
// goes.
const OPEN = [
  [0, 0, 0.925, 30, -1.6],
  [10, 0.12, 0.928, 29, -1.6],
  [43, 0.42, 0.9395, 25, -1.6],
  [77, 0.54, 0.95, 19, -1.4],
  [110, 0.64, 0.9595, 16, -1.1],
  [143, 0.76, 0.969, 11, -0.8],
  [177, 0.845, 0.977, 7, -0.5],
  [210, 0.91, 0.984, 4, -0.3],
  [243, 0.97, 0.992, 1.5, -0.1],
  [265, 1, 1, 0, 0],
];

const CLOSE = [
  [0, 1, 1, 0, 0],
  [50, 0.99, 0.998, 0, 0],
  [83, 0.965, 0.994, -1, 0],
  [117, 0.91, 0.9883, -2.5, 0],
  [150, 0.8, 0.9813, -7.5, 0],
  [183, 0.58, 0.971, -16, 0],
  [217, 0.24, 0.9606, -30, 0],
  [250, 0, 0.948, -45, 0],
];

function animate(win, frames) {
  if (!win.animate || (window.matchMedia && matchMedia('(prefers-reduced-motion: reduce)').matches)) {
    return null;
  }

  const T = frames[frames.length - 1][0];
  return win.animate(
    frames.map(([t, a, k, q, y]) => ({
      offset: t / T,
      opacity: a,
      transform: `translateY(${y}px) matrix3d(${k},0,0,0,0,${k},0,${q * 1e-5},0,0,1,0,0,0,0,1)`,
    })),
    { duration: T },
  );
}

// Windows' Default Beep (Windows 7: Windows Ding.wav), the one sound About makes: Adobe's projector
// plays none itself, Windows does for each click on a window that a dialog blocks, starting it again.
// Fetched by tools/win7ding.sh, silent without it.
let ding_ = null;
let beepCtx = null;
let beepSrc = null;

const loadDing = (player) => {
  const so = player && player.startOpts;
  if (ding_ || !so || !window.OfflineAudioContext) {
    return;
  }

  ding_ = Promise.resolve(
    so.asset
      ? so.asset('ding.wav')
      : fetch(new URL('ding.wav', so.assets || location.href).href).then((r) => {
          if (!r.ok) {
            throw r.status;
          }

          return r.arrayBuffer();
        }),
  )
    .then((b) =>
      new OfflineAudioContext(2, 1, 44100).decodeAudioData(
        b instanceof ArrayBuffer ? b : new Uint8Array(b).buffer,
      ),
    )
    .catch(() => null);
};

const ding = () =>
  ding_ &&
  ding_
    .then((b) => {
      if (!b) {
        return;
      }

      beepCtx = beepCtx || new AudioContext();
      if (beepSrc) {
        beepSrc.onended = null;
        beepSrc.stop();
      }

      const s = (beepSrc = beepCtx.createBufferSource());
      s.buffer = b;
      s.connect(beepCtx.destination);
      s.onended = () => {
        beepSrc = null;
        beepCtx.suspend();
      };

      beepCtx.resume();
      s.start();
    })
    .catch(() => {});

// centred on the player, as Flash Player draws its panel over the movie (the page's centre when there is
// none)
function dialog(title, body, width, player) {
  close();
  const w = document.createElement('div');
  w.className = 'win7 flash-window';
  w.id = 'flash-settings';
  w.style.cssText =
    'position:fixed;inset:0;z-index:2147483646;pointer-events:none;-webkit-user-select:none;user-select:none;cursor:default;color:#000;font:9pt "Segoe UI",SegoeUI,"Noto Sans",sans-serif';
  w.innerHTML =
    `<div class="window active"><div class="title-bar"><div class="title-bar-text"></div>` +
    `<div class="title-bar-controls"><button aria-label="Close" class="is-close"></button></div></div><div class="window-body has-space"></div></div>`;
  const win = w.firstChild;
  win.style.position = 'absolute';
  win.style.width = (width || 340) + 'px';
  win.style.pointerEvents = 'auto';
  w.querySelector('.title-bar-text').textContent = title;
  w.querySelector('.window-body').appendChild(body);
  w.querySelector('.is-close').addEventListener('click', close);

  // a window as Windows' own: only what can be edited has selectable text, the title bar drags it
  // (Escape puts it back, and it cannot be lost off the page). It is modal to the player as Adobe's: the
  // movie is covered, a click on it makes the frame blink; the rest of the page is like another program:
  // it gets its clicks, and the frame turns inactive, as it does when the browser loses the focus
  const bar = w.querySelector('.title-bar');
  const edits = (t) => t.closest && t.closest('input,textarea,select');

  // the glass's reflections stay where they are on the screen
  const shine = () => {
    win.style.setProperty('--shine-x', -parseFloat(win.style.left) + 'px');
    win.style.setProperty('--shine-y', -parseFloat(win.style.top) + 'px');
  };

  const move = (x, y) => {
    win.style.left = Math.round(Math.max(120 - win.offsetWidth, Math.min(innerWidth - 120, x))) + 'px';
    win.style.top = Math.round(Math.max(0, Math.min(innerHeight - 24, y))) + 'px';
    shine();
  };

  let drag = null;

  const drop = (back) => {
    if (!drag) {
      return;
    }

    const d = drag;
    drag = null;
    if (back) {
      move(d.left, d.top);
    } else if (d.moved) {
      put = [parseFloat(win.style.left), parseFloat(win.style.top)];
    }

    try {
      bar.releasePointerCapture(d.id);
    } catch (e) {
      /* the button is up */
    }
  };

  bar.style.touchAction = 'none';
  bar.addEventListener('pointerdown', (e) => {
    if (e.button || drag || e.target.closest('button')) {
      return;
    }

    drag = {
      id: e.pointerId,
      x: e.clientX,
      y: e.clientY,
      left: parseFloat(win.style.left),
      top: parseFloat(win.style.top),
    };
    bar.setPointerCapture(e.pointerId);
  });
  bar.addEventListener('pointermove', (e) => {
    if (
      drag &&
      e.pointerId === drag.id &&
      (drag.moved = drag.moved || e.clientX !== drag.x || e.clientY !== drag.y)
    ) {
      move(drag.left + e.clientX - drag.x, drag.top + e.clientY - drag.y);
    }
  });
  bar.addEventListener('pointerup', (e) => {
    if (drag && e.pointerId === drag.id) {
      drop();
    }
  });
  for (const t of ['pointercancel', 'lostpointercapture']) {
    bar.addEventListener(t, () => drop());
  }

  const cv = player && player.canvas;
  const shield = document.createElement('div');

  shield.style.cssText = 'position:absolute;pointer-events:auto;touch-action:none';
  shield.hidden = !cv;
  w.insertBefore(shield, win);
  loadDing(player);

  const cover = () => {
    if (!cv) {
      return;
    }

    const r = cv.getBoundingClientRect();
    Object.assign(shield.style, {
      left: r.left + 'px',
      top: r.top + 'px',
      width: r.width + 'px',
      height: r.height + 'px',
    });
  };

  // last: what has the focus in the window, for when it comes back
  let blink = 0;
  let last = win;

  const at = () => w.getRootNode().activeElement;
  const inside = () => !!at();

  const look = () => {
    if (!blink) {
      win.classList.toggle('active', inside() && document.hasFocus());
    }
  };

  const activate = () => {
    if (!inside()) {
      (last.isConnected ? last : win).focus({ preventScroll: true });
    }

    look();
  };

  shield.addEventListener('pointerdown', (e) => {
    e.preventDefault();
    activate();
    ding();
    if (blink) {
      return;
    }

    let n = 0;
    blink = setInterval(() => {
      win.classList.toggle('active', n % 2 === 1);
      if (++n === 6) {
        clearInterval(blink);
        blink = 0;
        look();
      }
    }, 70);
  });
  win.addEventListener('pointerdown', () => activate());

  const page = {
    // also where the click itself moves no focus
    pointerdown: (e) => {
      if (!e.composedPath().includes(w)) {
        if (inside()) {
          at().blur();
        }

        look();
      }
    },
    // the player cannot have the focus now
    focusin: (e) => {
      if (e.composedPath().includes(w)) {
        return;
      }

      if (cv && (e.target === cv || e.target === cv.getRootNode().host)) {
        activate();
      }

      look();
    },
    focusout: () => setTimeout(look),
    scroll: cover,
  };

  w.addEventListener('focusin', (e) => {
    last = e.target;
    look();
  });
  for (const t in page) {
    document.addEventListener(t, page[t], true);
  }

  const winFocus = () => look();

  const winBlur = () => {
    drop();
    setTimeout(look);
  };

  window.addEventListener('focus', winFocus);
  window.addEventListener('blur', winBlur);
  // the focus stays in the window
  w.addEventListener('mousedown', (e) => {
    if (!edits(e.target) && !e.target.closest('button,label,a')) {
      e.preventDefault();
    }
  });
  w.addEventListener('selectstart', (e) => {
    if (!edits(e.target)) {
      e.preventDefault();
    }
  });
  w.addEventListener('dragstart', (e) => e.preventDefault());
  // not the page's keys
  for (const t of ['keydown', 'keyup', 'keypress']) {
    w.addEventListener(t, (e) => e.stopPropagation());
  }

  w.addEventListener('keydown', (e) => {
    if (e.key === 'Escape') {
      e.preventDefault();
      if (drag) {
        drop(true);
      } else {
        close();
      }
    } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'a' && !edits(e.target)) {
      e.preventDefault();
    } // would select the page
    else if (e.key === 'Tab') {
      const f = [...win.querySelectorAll('button:not(.is-close),input,select,a[href]')].filter(
        (x) => x.offsetParent && !x.disabled,
      );

      const n = f.length;
      const i = f.indexOf(at());

      if (n && (e.shiftKey ? i <= 0 : i === n - 1)) {
        e.preventDefault();
        f[e.shiftKey ? n - 1 : 0].focus();
      }
    }
  });
  // where it was put: the middle of the player until it is dragged. A smaller page pushes it in, a
  // larger one gives its place back
  let put = null;

  const fit = () => {
    cover();
    if (drag) {
      return;
    }

    if (put) {
      move(put[0], put[1]);
    } else {
      w.place();
    }
  };

  const ro = cv && window.ResizeObserver ? new ResizeObserver(fit) : null;
  if (ro) {
    ro.observe(cv);
  }

  window.addEventListener('resize', fit);
  const root = layer(w);
  w.remove = ((rm) => () => {
    const had = inside();
    window.removeEventListener('resize', fit);
    window.removeEventListener('focus', winFocus);
    window.removeEventListener('blur', winBlur);
    for (const t in page) {
      document.removeEventListener(t, page[t], true);
    }

    if (ro) {
      ro.disconnect();
    }

    clearInterval(blink);
    shield.remove();
    w.id = 'flash-settings-closing';
    root.host.id = w.id + '-host';
    w.style.pointerEvents = win.style.pointerEvents = 'none';
    const a = win.isConnected && animate(win, CLOSE);
    if (a) {
      a.onfinish = a.oncancel = () => rm.call(w);
    } else {
      rm.call(w);
    }

    if (had && player && player.canvas && !player.stopped) {
      player.canvas.focus({ preventScroll: true });
    }
  })(w.remove);
  w.addEventListener('contextmenu', (e) => e.preventDefault());
  open_ = w;
  w.player = player;
  win.tabIndex = -1;
  win.style.outline = 'none';
  win.focus({ preventScroll: true });
  w.place = () => {
    const r =
      player && player.canvas
        ? player.canvas.getBoundingClientRect()
        : { left: 0, top: 0, width: innerWidth, height: innerHeight };

    const b = { width: win.offsetWidth, height: win.offsetHeight };
    win.style.left = Math.max(0, Math.min(innerWidth - b.width, r.left + (r.width - b.width) / 2)) + 'px';
    win.style.top = Math.max(0, Math.min(innerHeight - b.height, r.top + (r.height - b.height) / 2)) + 'px';
    shine();
  };

  cover();
  w.place();
  look();
  animate(win, OPEN);
  return w;
}

function tabbed(body, first) {
  const tabs = [...body.querySelectorAll('[role=tab]')];

  const pick = (t) => {
    for (const b of tabs) {
      const on = b === t;
      b.setAttribute('aria-selected', on);
      body.querySelector('#' + b.getAttribute('aria-controls')).hidden = !on;
    }
  };

  tabs.forEach((b) => b.addEventListener('click', () => pick(b)));
  pick(tabs[first]);
}

// by script: a page's Content-Security-Policy may forbid style attributes
const el = (h) => {
  const d = document.createElement('div');
  d.innerHTML = h.replace(/ style="/g, ' data-style="');
  for (const e of d.querySelectorAll('[data-style]')) {
    e.style.cssText = e.dataset.style;
    e.removeAttribute('data-style');
  }

  return d;
};

// Flash Player's own Settings panel: the settings movie built into Flash Player 35
// (tools/air/fp35settings.py -> assets/settings.swf, Adobe's data, built per workspace) played by a
// second AIR player on a 215 x 138 canvas centred over the movie, as SettingsManager::ShowSettings shows
// it (a modal layer: the movie gets no input meanwhile). The panel's body is 213 x 136; Flash Player
// draws its shadow, and the movie behind it, darkened by 30%. The page is SettingsManager's part
// (HandleSettingsDialog): it gives the movie the settings it keeps, and gets them back as
// reflashed-settings.invalid URLs (fp35settings.py) whenever one changes, with the movie's answer: 'ok'
// (Close), 'allow', 'klimit', ...
const W = 215;
const H = 138;
const BODY_W = 213;
const BODY_H = 136;
const SHADE = 'rgba(0,0,0,.298)';

const NUM = ['panel', 'gain', 'klimit'];
const BOOL = ['echosuppression', 'safefullscreen', 'allow', 'allowSecure', 'always', 'alwaysSecure'];

const swfCache = new Map();

const settingsSwf = (url, asset) => {
  if (!swfCache.has(url)) {
    swfCache.set(
      url,
      (asset ? asset('settings.swf') : fetch(url).then((r) => (r.ok ? r.arrayBuffer() : null))).catch(
        () => null,
      ),
    );
  }

  return swfCache.get(url);
};

const settingsUrl = (player) => {
  const so = player && player.startOpts;
  return so ? new URL('settings.swf', so.assets || location.href).href : null;
};

// pending: a storage request's answer(ok), until the user answers
let swfPlayer = null;
let pending = null;

function closeSwf() {
  if (swfPlayer) {
    try {
      swfPlayer.stop();
    } catch (e) {
      /* stopped */
    }

    swfPlayer = null;
  }

  if (pending) {
    const a = pending;
    pending = null;
    a(false);
  }
}

// SettingsManager::CanDisplay: the panel only opens when the player's area holds it whole
const canDisplay = (player) => {
  const r = player.canvas.getBoundingClientRect();
  return r.width >= W && r.height >= H;
};

// req: the site asks for something: more room (requestStorage: the settings movie's storage request,
// inputState.Mode 1) or, with req.privacy, the camera and microphone (requestPrivacy: Mode 2, whose
// buttons answer 1 and 0)
async function openSwf(player, req) {
  const url = settingsUrl(player);
  const bytes = url && (await settingsSwf(url, player.startOpts.asset));

  if (!bytes) {
    return false;
  }

  if (!canDisplay(player)) {
    if (req) {
      req.answer(false);
    }

    return 'small';
  }

  if (player.stopped) {
    return true;
  }

  close();

  const so = player.startOpts;
  const cv = player.canvas;
  const box = cv.parentNode;
  const dpr = so.dpr || window.devicePixelRatio || 1;

  const w = document.createElement('div');
  w.id = 'flash-settings';
  if (getComputedStyle(box).position === 'static') {
    box.style.position = 'relative';
  }

  // nothing shows until the movie has its tab ready (its first report): the panel then appears whole, as
  // Flash Player's
  w.style.cssText = `position:absolute;z-index:2147483646;overflow:hidden;background:${SHADE};line-height:0;opacity:0`;
  const shadow = document.createElement('div');
  shadow.style.cssText = `position:absolute;width:${BODY_W - 1}px;height:${BODY_H}px;background:${SHADE}`;
  const c = document.createElement('canvas');
  c.tabIndex = 0;
  c.style.cssText = `position:absolute;outline:none;clip-path:inset(0 ${W - BODY_W}px ${H - BODY_H}px 0)`;
  // centred in the player's area at 1:1 whatever the movie's scale mode (SettingsManager::DoLayout), on
  // whole device pixels; follows the area's size
  const snap = (v) => Math.round(v * dpr) / dpr;
  const note = document.createElement('div'); // over the tab's empty corner
  note.style.cssText =
    '-webkit-user-select:none;user-select:none;position:absolute;pointer-events:none;overflow:hidden;height:46px;color:#555;font:9px/11px Arial,"Liberation Sans",sans-serif';

  const place = () => {
    const b = cv.getBoundingClientRect();
    const x = snap(Math.floor((b.width - W) / 2));
    const y = snap(Math.floor((b.height - H) / 2));

    Object.assign(w.style, {
      left: cv.offsetLeft + 'px',
      top: cv.offsetTop + 'px',
      width: b.width + 'px',
      height: b.height + 'px',
    });
    Object.assign(c.style, { left: x + 'px', top: y + 'px' });
    Object.assign(shadow.style, { left: x + 3 + 'px', top: y + 3 + 'px' });
  };

  const at = (x, y, width) => {
    note.style.left = `calc(${c.style.left} + ${x}px)`;
    note.style.top = `calc(${c.style.top} + ${y}px)`;
    note.style.width = width + 'px';
  };

  place();
  const ro = window.ResizeObserver ? new ResizeObserver(place) : null;
  if (ro) {
    ro.observe(cv);
  }

  w.append(shadow, c, note);
  w.addEventListener('contextmenu', (e) => e.preventDefault());
  // the movie behind gets no input until the panel closes: clicks and keys stay with the panel
  for (const t of [
    'pointerdown',
    'pointerup',
    'pointermove',
    'mousedown',
    'mouseup',
    'mousemove',
    'click',
    'dblclick',
    'wheel',
    'touchstart',
    'touchend',
  ]) {
    w.addEventListener(
      t,
      (e) => {
        e.stopPropagation();
        if (e.target !== c && (t === 'pointerdown' || t === 'mousedown')) {
          e.preventDefault();
          c.focus();
        }
      },
      { passive: false },
    );
  }

  for (const t of ['keydown', 'keyup', 'keypress']) {
    w.addEventListener(t, (e) => e.stopPropagation());
  }

  layer(w, box);
  open_ = w;
  w.player = player;
  let timer = 0;
  w.remove = ((rm) => () => {
    clearInterval(timer);
    if (ro) {
      ro.disconnect();
    }

    closeSwf();
    rm.call(w);
    try {
      cv.focus();
    } catch (e) {
      /* gone */
    }
  })(w.remove);

  const swfUrl = so.swfUrl || location.href;
  const host = hostOf(swfUrl);
  const sec = isSecure(swfUrl);

  const usage = (check) => {
    try {
      return player.host.cmd('storage', check ? 1 : 0);
    } catch (e) {
      return used(host)[0];
    }
  };

  const vars = {
    is_Mode: req ? (req.privacy ? 2 : 1) : 0,
    is_domain: host,
    is_url: swfUrl,
    is_secure: sec,
    is_kcurrent: Math.ceil(usage() / 1024),
  };

  const ps = Object.assign({}, PLAYER, get().player);
  const ds = domain(host);

  for (const k in ps) {
    vars['ps_' + k] = ps[k];
  }

  for (const k in ds) {
    vars['ds_' + k] = ds[k];
  }

  const cap = player.host && player.host.capture;
  // the microphone in use when none was chosen
  vars.is_mic = cap ? cap.micName() : '';
  if (req) {
    pending = req.answer;
  }

  const val = (k, v) =>
    v === '' || v === 'undefined'
      ? undefined
      : NUM.includes(k)
        ? Number(v)
        : BOOL.includes(k)
          ? v === 'true'
          : v;

  const respond = (u) => {
    const m = /^http:\/\/reflashed-settings\.invalid\/([^?]*)\??(.*)$/.exec(u);
    if (!m) {
      return;
    }

    // the help button showed a page of Adobe's site, gone now; not while a movie waits for an answer
    if (m[1] === 'help') {
      if (!req && open_ === w) {
        close();
        global_(player);
      }

      return;
    }

    if (open_ !== w) {
      return;
    }

    const p = {};
    const d = {};

    for (const [k, v] of new URLSearchParams(m[2])) {
      const o = k.startsWith('ps_') ? p : k.startsWith('ds_') ? d : null;
      const n = k.slice(3);
      const x = val(n, v);

      if (o && x !== undefined) {
        o[n] = x;
      }
    }

    if (!req) {
      setPlayer(p);
    }

    const what = decodeURIComponent(m[1]);
    if (p.panel !== undefined) {
      tab = p.panel;
    }

    // the movie's devices, and the tab's own
    if (!req && /^(defaultCamera|defaultMicrophone|gain|echosuppression)$/.test(what)) {
      for (const h of [player.host, swfPlayer && swfPlayer.host]) {
        if (h && h.capture) {
          h.capture.settingChanged(what);
        }
      }
    }

    if (!req || !req.privacy) {
      setDomain(host, d);
    }

    w.style.opacity = 1;
    if (req && req.privacy) {
      if (/^[01]$|^-1$/.test(what) && pending) {
        const a = pending;
        pending = null;
        a(what === '1');
        close();
      }

      return;
    }

    if (what === 'ok') {
      if (req && pending) {
        const a = pending;
        pending = null;
        a(d.klimit === -2);
      }

      close();
    } // Allow made klimit -2, Deny leaves it
    else if (what === 'allow' || what === 'always') {
      if (what === 'allow') {
        session[host + (sec ? 'Secure' : '')] = d[sec ? 'allowSecure' : 'allow'] ? 'allow' : 'deny';
      }

      tellPrivacy(player);
    } else if (what === 'klimit') {
      usage(true);
    } // less than what is stored: it is all deleted
  };

  // What a browser adds to the two device tabs: it asks before it gives a device (Adobe's camera picture
  // starts with a click; the microphone's meter does here too, instead of asking because the tab was
  // opened), and it may refuse
  let tab = req ? -1 : ps.panel;

  const MICTAB = 2;
  const CAMTAB = 3;

  const deviceOf = () => (tab === MICTAB ? 2 : tab === CAMTAB ? 1 : 0);
  const panelCap = () => swfPlayer && swfPlayer.host && swfPlayer.host.capture;

  const tell = () => {
    const k = deviceOf();
    const pc = panelCap();
    const s = k && pc ? pc.state(k) : '';
    const n = k === 1 ? 'camera' : 'microphone';

    const t =
      {
        prompt: k === 2 ? 'Click here to test the microphone.' : '',
        asking: 'Waiting for your answer to the browser.',
        denied: `The browser blocks the ${n} on this site.`,
        busy: `The ${n} is in use or does not work.`,
        none: 'The browser gives devices only to https pages.',
        missing: k === 2 ? 'No microphone found.' : '',
      }[s] || '';

    if (note.textContent !== t) {
      note.textContent = t;
    }

    const ask = t && /^(prompt|busy)$/.test(s);
    note.style.pointerEvents = ask ? 'auto' : 'none';
    note.style.cursor = ask ? 'pointer' : 'default';
    if (t) {
      at(k === 1 ? 78 : 143, 57, k === 1 ? 126 : 62);
    }
  };

  if (!req) {
    timer = setInterval(tell, 150);
  }

  const request = () => {
    const k = deviceOf();
    const pc = panelCap();

    if (k && pc && (k === 2 || pc.state(k) === 'busy')) {
      pc.request(k);
    }
  };

  note.addEventListener('click', request);
  c.addEventListener('click', (e) => {
    const y = e.clientY - c.getBoundingClientRect().top;
    if (y > 34 && y < 104) {
      request();
    }
  });
  const px = (n) => Math.round(n * dpr) / dpr;
  try {
    swfPlayer = await start(
      c,
      Object.assign({}, so, {
        player: null,
        swf: new Uint8Array(bytes),
        swfAgain: null,
        swfUrl: url,
        appSandbox: true,
        name: 'settings.swf',
        store: null,
        size: () => [px(W), px(H)],
        flashVars: new URLSearchParams(vars).toString(),
        eiTarget: {},
        objectId: '',
        keys: c,
        menu: false,
        privacy: () => 'allow',
        capturePrompt: (kind) => kind === 1,
        openURL: respond,
        allowScriptAccess: 'always',
        allowNetworking: 'all',
        log: () => {},
        onError: () => close(),
      }),
    );
    if (open_ !== w) {
      closeSwf();
    } else {
      c.focus();
    }
  } catch (e) {
    close();
    return false;
  }

  return true;
}

async function open(player, panel) {
  // true, or 'small': the player's area is smaller than the panel, nothing opens
  if (await openSwf(player)) {
    return;
  }

  openHtml(player, panel === 1 ? 'storage' : undefined);
}

// Global Settings: Adobe's was a page of its site (gone now) that set Flash Player up for every site.
// The browser extension has a settings page for that (options.globalSettings opens it). A site that
// brings the player itself gets this window instead, for all movies of the site: a page can keep nothing
// for other sites. The choices are "opts" in the record: web/reflashed.js puts them before what the page
// asks for, as it does with the extension's; the third tab is Adobe's Website Storage and Website
// Privacy panels.
const OPTS = {
  playing: [
    [
      'autoplay',
      'Start movies',
      [
        ['', 'as the site asks'],
        ['on', 'at once'],
        ['auto', 'at once when sound may play'],
        ['off', 'when I click'],
      ],
    ],
    [
      'volume',
      'Sound volume',
      [
        ['', 'as the site asks'],
        [1, '100%'],
        [0.75, '75%'],
        [0.5, '50%'],
        [0.25, '25%'],
        [0, 'silent'],
      ],
    ],
    [
      'quality',
      'Quality',
      [
        ['', 'as the site asks'],
        ['low', 'low'],
        ['medium', 'medium'],
        ['high', 'high'],
        ['best', 'best'],
      ],
    ],
    [
      'hwVideo',
      'Hardware video decoding',
      [
        ['', 'on'],
        [false, 'off'],
      ],
    ],
  ],
  privacy: [
    [
      'storage',
      'Storing data on this computer',
      [
        ['', 'as the site asks'],
        ['ask', 'ask above 100 KB'],
        ['allow', 'always allow'],
        ['deny', 'never'],
      ],
    ],
    [
      'camera',
      'Camera and microphone',
      [
        ['', 'as the site asks'],
        ['ask', 'ask'],
        ['deny', 'never'],
      ],
    ],
    [
      'openUrl',
      'Links that movies open',
      [
        ['', 'as the site asks'],
        ['confirm', 'ask first'],
        ['deny', 'never open'],
      ],
    ],
  ],
};

// the sites movies came from that keep data or have an answer here
function sites() {
  const s = ls();
  const out = new Set(Object.keys(get().domains));

  if (s) {
    for (let i = 0; i < s.length; i++) {
      const m = /^reflashed:so:\/Documents\/#SharedObjects\/[^/]+\/#?([^/]+)\/.*\.sol$/.exec(s.key(i) || '');

      if (m) {
        out.add(m[1]);
      }
    }
  }

  return [...out]
    .filter((h) => {
      const d = domain(h);
      return used(h)[1] || d.klimit !== DOM.klimit || d.always || d.alwaysSecure;
    })
    .sort();
}

function global_(player) {
  const own = player && player.startOpts && player.startOpts.globalSettings;
  if (own) {
    Promise.resolve()
      .then(own)
      .catch((e) => console.info('Global Settings: ' + ((e && e.message) || e)));
    return;
  }

  if (open_) {
    return;
  }

  if (document.fullscreenElement) {
    document.exitFullscreen().then(
      () => openGlobal(player),
      () => {},
    );
    return;
  }

  openGlobal(player);
}

function openGlobal(player) {
  const row = ([k, label], i) =>
    `<div class="field-row" style="display:flex;align-items:center;margin:0 0 9px"><label for="fs-g-${k}" style="flex:1">${label}</label><select id="fs-g-${k}" data-opt="${k}" style="width:190px"></select></div>`;

  const body =
    el(`<menu role="tablist" aria-label="Global Settings"><button role="tab" aria-controls="fs-g1">Playing</button><button role="tab" aria-controls="fs-g2">Privacy</button><button role="tab" aria-controls="fs-g3">Stored Data</button></menu>
<article role="tabpanel" style="height:150px;box-sizing:border-box" id="fs-g1">${OPTS.playing.map(row).join('')}</article><article role="tabpanel" style="height:150px;box-sizing:border-box" id="fs-g2" hidden>${OPTS.privacy.map(row).join('')}</article>
<article role="tabpanel" style="height:150px;box-sizing:border-box" id="fs-g3" hidden><div class="fs-sites" style="height:86px;overflow:auto;background:#fff;border:1px solid #8e8f8f"></div><div style="display:flex;align-items:center;margin-top:8px"><span class="fs-all" style="flex:1"></span><button type="button" class="fs-delall">Delete all</button></div></article>
<section style="display:flex;align-items:center;gap:10px;margin-top:10px"><span class="fs-note" style="flex:1"></span><button type="button" class="fs-ok">Close</button></section>`);

  const $ = (q) => body.querySelector(q);
  const here = location.hostname || 'this page';

  $('.fs-note').textContent = `For all Flash movies on ${here}, from the next time its page loads.`;
  try {
    ls().setItem(KEY + ':try', '1');
    ls().removeItem(KEY + ':try');
  } catch (e) {
    $('.fs-note').textContent = 'The browser does not let this page keep settings.';
  }

  const saved = get().opts || {};
  for (const [k, , list] of [...OPTS.playing, ...OPTS.privacy]) {
    const sel = $(`[data-opt=${k}]`);
    list.forEach(([v, t], i) => {
      const o = document.createElement('option');
      o.value = i;
      o.textContent = t;
      o.selected = saved[k] === undefined ? !i : saved[k] === v;
      sel.append(o);
    });
    sel.addEventListener('change', () => {
      const c = get();
      const v = list[+sel.value][0];

      c.opts = c.opts || {};
      if (v === '') {
        delete c.opts[k];
      } else {
        c.opts[k] = v;
      }

      set(c);
    });
  }

  // deleting takes a second click on the same button: these are saved games
  const twice = (b, f) => {
    const t = b.textContent;
    b.addEventListener('click', () => {
      if (b.dataset.sure) {
        f();
      } else {
        b.dataset.sure = 1;
        b.textContent = 'Sure?';
      }
    });
    b.addEventListener('blur', () => {
      delete b.dataset.sure;
      b.textContent = t;
    });
  };

  const forget = (h) => {
    clear(h);
    const c = get();
    delete c.domains[h];
    set(c);
    delete session[h];
    delete session[h + 'Secure'];
  };

  const changed = () => {
    if (player) {
      tellPrivacy(player);
    }

    list();
    $('.fs-ok').focus();
  };

  const list = () => {
    const hs = sites();
    const box = $('.fs-sites');

    box.textContent = '';
    let n = 0;
    for (const h of hs) {
      const d = domain(h);
      const u = used(h)[0];
      const r = document.createElement('div');

      n += u;
      r.className = 'fs-site';
      r.style.cssText =
        'display:flex;align-items:center;gap:6px;padding:3px 6px;border-bottom:1px solid #e3e3e3';
      r.append(
        ...el(
          '<b style="flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-weight:400"></b><span style="width:62px;text-align:right"></span><select title="Camera and microphone" aria-label="Camera and microphone" style="width:104px"><option value="ask">camera: ask</option><option value="allow">camera: allow</option><option value="deny">camera: deny</option></select><button type="button" style="min-width:62px">Delete</button>',
        ).childNodes,
      );
      r.firstChild.textContent = r.firstChild.title = h;
      r.children[1].textContent = kb(u);

      const sec = d.alwaysSecure ? 'Secure' : '';
      const cam = r.children[2];

      cam.value = d['always' + sec] ? (d['allow' + sec] ? 'allow' : 'deny') : 'ask';
      cam.addEventListener('change', () => {
        const on = cam.value !== 'ask';
        const ok = cam.value === 'allow';

        setDomain(h, { always: on, alwaysSecure: on, allow: ok, allowSecure: ok });
        delete session[h];
        delete session[h + 'Secure'];
        if (player) {
          tellPrivacy(player);
        }
      });
      twice(r.children[3], () => {
        forget(h);
        changed();
      });
      box.append(r);
    }

    if (!hs.length) {
      const p = document.createElement('p');
      p.style.cssText = 'margin:8px;color:#666';
      p.textContent = 'No movie has stored anything here.';
      box.append(p);
    }

    $('.fs-all').textContent = `${kb(n)} in all`;
    $('.fs-delall').disabled = !hs.length;
  };

  twice($('.fs-delall'), () => {
    sites().forEach(forget);
    changed();
  });
  list();
  $('.fs-ok').addEventListener('click', close);
  tabbed(body, 0);
  dialog('Reflashed Global Settings', body, Math.min(430, innerWidth - 8), player);
}

// SettingsManager::ShowSettings: the menu's Settings... (panel -1: the tab last shown) and Global
// Settings... (4: the Settings Manager), and the movie's Security.showSettings() / System.showSettings()
function show(player, panel) {
  if (panel === 4) {
    return global_(player);
  }

  if (panel >= 0) {
    setPlayer({ panel });
  }

  if (open_) {
    return;
  } // one at a time

  return open(player, panel);
}

// a movie's flush() needs more room than its site may keep: Flash Player's storage request, answered once
async function requestStorage(player, req) {
  if (pending) {
    req.answer(false);
    return;
  }

  // 'small': refused, as Flash Player can't show the request
  if (await openSwf(player, req)) {
    return;
  }

  const host = hostOf((player && player.startOpts && player.startOpts.swfUrl) || location.href);

  const body =
    el(`<p><b class="fs-host"></b> is requesting permission to store information on your computer.</p>
<p>Requested: up to <span class="fs-need"></span><br>Currently used: <span class="fs-used"></span></p>
<section style="display:flex;justify-content:flex-end;gap:6px;margin-top:10px"><button type="button" class="fs-allow">Allow</button><button type="button" class="fs-deny">Deny</button></section>`);

  body.querySelector('.fs-host').textContent = host;
  body.querySelector('.fs-need').textContent = kb(req.need);
  body.querySelector('.fs-used').textContent = kb(req.used);
  pending = req.answer;

  const answer = (ok) => {
    if (ok) {
      setDomain(host, { klimit: -2 });
    }

    const a = pending;
    pending = null;
    close();
    if (a) {
      a(ok);
    }
  };

  body.querySelector('.fs-allow').addEventListener('click', () => answer(true));
  body.querySelector('.fs-deny').addEventListener('click', () => answer(false));
  const w = dialog('Reflashed Settings', body, 340, player);
  w.remove = ((rm) => () => {
    rm.call(w);
    if (pending) {
      const a = pending;
      pending = null;
      a(false);
    }
  })(w.remove);
}

// a movie wants the camera or microphone and the site has no answer yet: Flash Player's question,
// answered for this session (the panel's "Remember" keeps it). A player too small for it gets no
// question, and no device
const tellPrivacy = (player) => {
  try {
    player.host.privacyChanged();
  } catch (e) {
    /* no player */
  }
};

async function requestPrivacy(player, answer) {
  const url = (player && player.startOpts && player.startOpts.swfUrl) || location.href;
  const host = hostOf(url);
  const key = host + (isSecure(url) ? 'Secure' : '');

  if (open_ || pending) {
    answer(false);
    return;
  }

  let done = false;

  const said = (ok) => {
    if (done) {
      return;
    }

    done = true;
    session[key] = ok ? 'allow' : 'deny';
    answer(ok);
  };

  if (!canDisplay(player)) {
    answer(false);
    return;
  }

  if (await openSwf(player, { privacy: true, answer: said })) {
    if (player.stopped) {
      answer(false);
    }

    return;
  }

  const body =
    el(`<p><b class="fs-host"></b> is requesting access to your camera and microphone. If you click Allow, you may be recorded.</p>
<section style="display:flex;justify-content:flex-end;gap:6px;margin-top:10px"><button type="button" class="fs-allow">Allow</button><button type="button" class="fs-deny">Deny</button></section>`);

  body.querySelector('.fs-host').textContent = host;
  body.querySelector('.fs-allow').addEventListener('click', () => {
    said(true);
    close();
  });
  body.querySelector('.fs-deny').addEventListener('click', close);
  const w = dialog('Reflashed Settings', body, 340, player);
  w.remove = ((rm) => () => {
    rm.call(w);
    said(false);
  })(w.remove);
}

function openHtml(player, tab) {
  const host = hostOf((player && player.startOpts && player.startOpts.swfUrl) || location.href);
  const d = domain(host);

  const sec = isSecure((player && player.startOpts && player.startOpts.swfUrl) || location.href)
    ? 'Secure'
    : '';

  const body =
    el(`<menu role="tablist" aria-label="Flash Player Settings"><button role="tab" aria-controls="fs-privacy">Privacy</button><button role="tab" aria-controls="fs-storage">Local Storage</button></menu>
<article role="tabpanel" id="fs-privacy"><p>Allow <b class="fs-host"></b> to use your camera and microphone?</p>
<div class="group"><div><input type="radio" id="fs-p-ask" name="fs-p" value="ask"><label for="fs-p-ask">Ask me when a movie wants them</label></div>
<div><input type="radio" id="fs-p-allow" name="fs-p" value="allow"><label for="fs-p-allow">Allow</label></div>
<div><input type="radio" id="fs-p-deny" name="fs-p" value="deny"><label for="fs-p-deny">Deny</label></div></div></article>
<article role="tabpanel" id="fs-storage" hidden><p>Local storage for <b class="fs-host"></b></p>
<p>Currently used: <span class="fs-used"></span></p>
<div class="field-row"><label for="fs-limit">Limit:</label><select id="fs-limit"></select></div>
<p><button type="button" class="fs-del">Delete stored data</button></p></article>
<section style="display:flex;justify-content:flex-end;margin-top:10px"><button type="button" class="fs-ok">Close</button></section>`);

  body.querySelectorAll('.fs-host').forEach((b) => {
    b.textContent = host;
  });
  const sel = body.querySelector('#fs-limit');
  LIMITS.forEach(([t], i) => {
    const o = document.createElement('option');
    o.value = i;
    o.textContent = t;
    if (LIMITS[i][1] === d.klimit) {
      o.selected = true;
    }

    sel.appendChild(o);
  });
  sel.addEventListener('change', () => {
    setDomain(host, { klimit: LIMITS[+sel.value][1] });
    try {
      player.host.cmd('storage', 1);
    } catch (e) {
      /* no player */
    }

    showUsed();
  });
  body.querySelector('#fs-p-' + (d['always' + sec] ? (d['allow' + sec] ? 'allow' : 'deny') : 'ask')).checked =
    true;
  body.querySelectorAll('input[name=fs-p]').forEach((r) =>
    r.addEventListener('change', () => {
      setDomain(host, { ['always' + sec]: r.value !== 'ask', ['allow' + sec]: r.value === 'allow' });
      delete session[host + sec];
      tellPrivacy(player);
    }),
  );

  const showUsed = () => {
    const [n, f] = used(host);
    body.querySelector('.fs-used').textContent = kb(n) + (f ? ` in ${f} file${f > 1 ? 's' : ''}` : '');
  };

  showUsed();
  body.querySelector('.fs-del').addEventListener('click', () => {
    clear(host);
    showUsed();
  });
  body.querySelector('.fs-ok').addEventListener('click', close);
  tabbed(body, tab === 'storage' ? 1 : 0);
  dialog('Reflashed Settings', body, 340, player);
}

// Flash Player's About box: the dialog of its Windows projector (333 x 72 dialog units of MS Sans Serif
// 8, so 1.5 x 1.625 pixels each), whose controls keep the classic look. The icon is Reflashed's
// (extension/icons/reflashed.svg); then the credits and Adobe's text; the first line's tooltip says what
// this player is made of.
function about(player) {
  const js = player && player.host && player.host.jitStats;
  const at = (x, y, w, h) => `position:absolute;margin:0;left:${x}px;top:${y}px;width:${w}px;height:${h}px`;

  const F =
    "font:11px/13px 'Microsoft Sans Serif','MS Sans Serif',Tahoma,Arial,'Liberation Sans',sans-serif;color:#000;white-space:normal;";

  const body =
    el(`<svg style="${at(12, 13, 30, 29)}" viewBox="0 0 256 256"><defs><linearGradient id="fs-ab" gradientUnits="userSpaceOnUse" x1="83.6" y1="8.2" x2="172.4" y2="248"><stop stop-color="#01752b"/><stop offset=".48" stop-color="#065b25"/><stop offset="1" stop-color="#053a18"/></linearGradient>
<radialGradient id="fs-ac" gradientUnits="userSpaceOnUse" cx="34" cy="40" r="197.2"><stop offset=".06" stop-color="#009e3a" stop-opacity=".85"/><stop offset=".32" stop-color="#009e3a" stop-opacity=".65"/><stop offset=".69" stop-color="#009e3a" stop-opacity=".35"/><stop offset="1" stop-color="#137738" stop-opacity="0"/></radialGradient></defs>
<path fill="url(#fs-ab)" d="M0 0h256v256H0z"/><path fill="url(#fs-ac)" d="M0 0h256v256H0z"/><path fill="#fff" d="M216.4 146.25 222.6 102.45 207.35 108.45 204.2 104.05Q164.7 44 50.55 90.45L29.4 98.65 130.3 193.7 150.75 172.05 87.3 112.2Q104.55 106.55 119 104.35 160.2 98.05 178.5 119.75L165.5 124.85Z"/></svg>
<p class="fs-name" style="${F}${at(48, 11, 52, 13)}">Reflashed</p>
<p style="${F}${at(100, 11, 314, 13)}"><a class="fs-link" href="https://reflashed.pages.dev/" target="_blank" rel="noopener" style="all:unset;color:#0066cc;text-decoration:underline;cursor:pointer">reflashed.pages.dev</a></p>
<p class="fs-by" style="${F}${at(48, 31, 366, 13)}">Created by logicLayer, with icon and interface design by Lily (ZesCrew2).</p>
<p class="fs-by" style="${F}${at(48, 50, 444, 13)}">Special thanks to djaye for valuable insight.</p>
<p class="fs-tm" style="${F}white-space:nowrap;${at(48, 70, 444, 26)}"><span>Copyright 1996-2020 Adobe.&nbsp; All Rights Reserved. Adobe and Flash are either trademarks or</span><br>registered trademarks in the United States and/or other countries.</p>
<button type="button" class="fs-ok classic" style="${F}${at(418, 11, 71, 23)}">OK</button>`);

  body.style.cssText = 'position:relative;width:500px;height:117px';
  body.querySelector('.fs-name').title =
    `Reflashed: Adobe AIR 32's runtime with Flash Player 35's ActionScript 1 and 2 engine, compiled to WebAssembly.\nActionScript 3 JIT: ${js && js.n ? `on, ${js.n} methods compiled` : 'off'}\nFonts: Liberation 2.1.5 (SIL Open Font License 1.1). Menus: 7.css (MIT).`;
  const ok = body.querySelector('.fs-ok');
  ok.addEventListener('click', close);
  for (const t of ['keydown', 'keyup', 'blur']) {
    ok.addEventListener(t, (e) => ok.classList.toggle('down', t === 'keydown' && e.key === ' '));
  }

  const link = body.querySelector('a');
  for (const t of ['focus', 'blur']) {
    link.addEventListener(t, () => {
      link.style.outline = t === 'focus' && link.matches(':focus-visible') ? '1px dotted #000' : '';
    });
  }

  const w = dialog('Reflashed', body, 0, player);
  w.querySelector('.window-body').style.padding = 0;
  w.querySelector('.window').style.width = 'auto';

  // MS Sans Serif is narrower than what stands in for it: the long line ends where it does in Flash
  // Player's box, left of the button's edge
  const line = body.querySelector('.fs-tm span');
  const over = line.offsetWidth - 428;

  if (over > 0) {
    for (const p of body.querySelectorAll('p')) {
      p.style.letterSpacing = -over / line.textContent.length + 'px';
    }
  }

  w.place();
  ok.focus({ preventScroll: true });
}

// the player went away: so does its panel
const closeFor = (player) => {
  if (open_ && open_.player === player) {
    close();
  }
};

export const FlashSettings = {
  open,
  show,
  openHtml,
  about,
  close,
  closeFor,
  canDisplay,
  get,
  set,
  domain,
  limitBytes,
  privacy,
  playerSetting,
  used,
  clear,
  requestStorage,
  requestPrivacy,
};

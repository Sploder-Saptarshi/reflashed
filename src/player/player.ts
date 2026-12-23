// @ts-nocheck
// One AIR-engine Flash player on a canvas: air_player.wasm with the SWF packaged as an AIR app bundle
// (airhost.js), WebGL2 through airgl.js / gles2.js, input, the context menu (ctxmenu.js) and the Settings
// panel (airsettings.js). Used by the test page (air.js) and the <reflashed-player> element
// (web/reflashed.js, engine "air").
//
// AIRPlayer.start(canvas, o) -> player object, running:
// o.swf SWF bytes (ArrayBuffer or Uint8Array) o.swfUrl its absolute URL (relative loads, storage)
// o.swfAgain optional address of the same bytes: a big movie is then dropped once the player has read it
//   o.name          file name for the bundle (default from swfUrl or movie.swf)
//   o.wasm          air_player.wasm: ArrayBuffer or WebAssembly.Module
//   o.sigs          gles2_sigs.json merged with gl_extra.json
//   o.assets        base URL of fonts/ (Liberation TTFs)
// o.size() the stage's CSS size [w, h] now o.dpr device pixel ratio (default window's)
// o.flashVars, o.quality ('low'|'medium'|'high'), o.jit (false: interpreter only), o.store (Storage or
// null),
// o.keys element whose key events go to the movie (default window), o.log(s), o.verbose, o.trace...
// o.eiTarget object ExternalInterface callbacks are added to (default the player object); o.objectId its
// id
//   o.confirmURL    true: ask the visitor before a movie opens a link
// o.menu false: no context menu o.openURL(u, target, post, headers) where navigateToURL/getURL go
// o.allowScriptAccess, o.allowNetworking the HTML parameters; o.pageUrl the page they are checked against
// (default: this one)
// o.storageLimit(url) bytes a movie's site may keep in SharedObjects (-1 none; default: the Settings
// panel's, 100 KB)
// o.socketProxy where TCP connections go, as WebSockets (see tools/socketproxy.js): a URL with {host},
// {port} and {tls}, a list
// [{ host, port, proxyUrl }], or a function (host, port, tls) giving a URL or null; default: refused
// o.params the HTML parameters { scale, salign, bgcolor, menu, wmode, base, play, loop }, as the page has
// them; forceScale, forceAlign: the movie cannot change those
// o.frameRate frames a second, whatever the movie says o.playerVersion the version number the movie sees
// (32)
// o.scriptSeconds how long a script may run (15) o.wheel 'page': the wheel scrolls the page too
// o.gamepad a pad's buttons as keys: { south: 32, 'dpad-left': 37, ... } (Ruffle's names, key codes)
// o.onFrame() after each turn
// o.baseUrl the page's base address: relative addresses in the movie are the page's, as in the browser
// (default: the SWF's)
//   o.rewriteUrl(url) where a load really goes (the movie sees the address it asked for)
//   o.fonts         device fonts: { 'Font name': 'url of a TrueType file' }, before the built-in ones
// o.fetch, o.compile(bytes), o.asset(name), o.assetSync(name) instead of fetch, new WebAssembly.Module and
// o.assets (browser extension)
//   o.workers       false: no ActionScript Workers              o.volume   0 to 1
//   o.privacy()     'allow', 'deny' or 'ask': camera and microphone (default: the Settings panel's)
// o.storageRequest({url, need, used, answer(ok)}) a flush() needs more room (default: the Settings panel
// asks the user)
// player: { canvas, host, gl, frames, busyMs, error, resize(), pause(), resume(), stop(), setVolume(v),
// call(op, args) (the plug-in's methods, plat/pageapi.c), menuAt(), cmd(name, arg), dpr }

import * as contextMenu from '../menu/context-menu';
import { makeAIRHost } from './host';
import { FlashSettings } from './settings';

// getURL / navigateToURL as the browser plugin did them: NPN_GetURL(address, target) and
// NPN_PostURL(address, target, data)
const navigate = (u, target, post, headers) => {
  if (!post) {
    window.open(u, target);
    return;
  }

  const ct = /^content-type:\s*([^\r\n]*)/im.exec(headers || '');
  const f = document.createElement('form');
  const text = new TextDecoder().decode(post);

  f.method = 'post';
  f.action = u;
  f.target = target;
  f.hidden = true;

  const add = (k, v) => {
    const i = document.createElement('textarea');
    i.name = k;
    i.value = v;
    f.append(i);
  };

  if (ct && !/^application\/x-www-form-urlencoded/i.test(ct[1])) {
    // anything else goes as the raw text ("name=value" of a text/plain form)
    f.enctype = 'text/plain';
    const e = text.indexOf('=');
    add(e < 0 ? text : text.slice(0, e), e < 0 ? '' : text.slice(e + 1));
  } else {
    for (const [k, v] of new URLSearchParams(text)) {
      add(k, v);
    }
  }

  document.body.append(f);
  HTMLFormElement.prototype.submit.call(f);
  f.remove();
};

// a key's name by its code, on a US keyboard
const NAMES = {
  8: 'Backspace',
  9: 'Tab',
  13: 'Enter',
  16: 'Shift',
  17: 'Control',
  18: 'Alt',
  20: 'CapsLock',
  27: 'Escape',
  32: ' ',
  33: 'PageUp',
  34: 'PageDown',
  35: 'End',
  36: 'Home',
  37: 'ArrowLeft',
  38: 'ArrowUp',
  39: 'ArrowRight',
  40: 'ArrowDown',
  45: 'Insert',
  46: 'Delete',
  106: '*',
  107: '+',
  109: '-',
  110: '.',
  111: '/',
  186: ';',
  187: '=',
  188: ',',
  189: '-',
  190: '.',
  191: '/',
  192: '`',
  219: '[',
  220: '\\',
  221: ']',
  222: "'",
};

const keyName = (c) =>
  NAMES[c] ||
  (c > 47 && c < 58
    ? String.fromCharCode(c)
    : c > 64 && c < 91
      ? String.fromCharCode(c + 32)
      : c > 95 && c < 106
        ? String(c - 96)
        : c > 111 && c < 124
          ? 'F' + (c - 111)
          : '');

const topUrl = () => {
  try {
    return window.top.location.href;
  } catch (e) {
    const a = location.ancestorOrigins;
    return a && a.length ? a[a.length - 1] + '/' : '';
  }
};

const fetchSyncBytes = (url) => {
  const r = new XMLHttpRequest();
  r.open('GET', url, false);
  r.overrideMimeType('text/plain; charset=x-user-defined');
  r.send();
  if (r.status !== 200 && r.status !== 0) {
    return null;
  }

  const t = r.responseText;
  const b = new Uint8Array(t.length);

  for (let i = 0; i < t.length; i++) {
    b[i] = t.charCodeAt(i) & 255;
  }

  return b;
};

// device fonts: the player reads TrueType tables (CGFontCopyTableForTag) by family or PostScript name;
// the page has no access to the system's font files, so each name maps to one of the Liberation fonts
// (SIL OFL, the metrics of Arial, Times New Roman and Courier New), loaded on first use with a
// synchronous request (the player asks in the middle of laying out text). One cache for every player on
// the page.
const fontFiles = new Map();

// what AIR for iOS asks for in their place
const DEVICE = [
  [/^helvetica/, '_sans'],
  [/^timesnewromanps/, '_serif'],
  [/^couriernewps/, '_typewriter'],
];

const makeFontTables = (base, log, fontLog, own, assetSync) => {
  const mine = new Map(Object.entries(own || {}).map(([k, v]) => [k.toLowerCase(), v]));
  const cache = new Map();
  return (name) => {
    if (cache.has(name)) {
      return cache.get(name);
    }

    const n = name.toLowerCase();
    const bold = /bold|black|heavy|semibold|demi/.test(n);
    const italic = /italic|oblique/.test(n);

    const fam = /courier|mono|typewriter|consol|menlo|monaco|lucida console/.test(n)
      ? 'Mono'
      : /times|serif|georgia|garamond|palatino|cambria|book|roman/.test(n) && !/sans/.test(n)
        ? 'Serif'
        : 'Sans';

    const custom =
      mine.get(n) ||
      mine.get(n.replace(/[-,\s]*(bold|italic|oblique|regular)+/g, '').trim()) ||
      mine.get(DEVICE.find(([r]) => r.test(n))?.[1]);

    const file = custom
      ? new URL(custom, document.baseURI).href
      : new URL(
          `fonts/Liberation${fam}-${bold && italic ? 'BoldItalic' : bold ? 'Bold' : italic ? 'Italic' : 'Regular'}.ttf`,
          base,
        ).href;

    let t = fontFiles.get(file);
    if (!t) {
      t = new Map();
      try {
        const b = assetSync && !custom ? assetSync(file.slice(file.indexOf('fonts/'))) : fetchSyncBytes(file);

        if (b) {
          const d = new DataView(b.buffer);
          const num = d.getUint16(4);

          for (let i = 0; i < num; i++) {
            const e = 12 + i * 16;
            const off = d.getUint32(e + 8);
            const len = d.getUint32(e + 12);

            t.set(d.getUint32(e), b.subarray(off, off + len));
          }
        }
      } catch (e) {
        log('font ' + file + ': ' + e.message);
      }

      fontFiles.set(file, t);
    }

    if (fontLog) {
      log(`font ${name} -> ${file}`);
    }

    cache.set(name, t);
    return t;
  };
};

const download = (n, b) => {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob([b]));
  a.download = n;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 60000);
};

// FileReference's dialogs, as the browser has them: its own file picker; to save, its save dialog where
// there is one (Chromium, not inside another site's frame), or else the browser's download, which asks
// or not as the user has set it
async function fileDialog(q) {
  // the browser would not show one
  if (navigator.userActivation && !navigator.userActivation.isActive) {
    return null;
  }

  if (q.kind === 'save') {
    if (window.showSaveFilePicker) {
      try {
        const h = await window.showSaveFilePicker(q.name ? { suggestedName: q.name } : {});
        return {
          name: h.name,
          write: async (b) => {
            const w = await h.createWritable();
            await w.write(b);
            await w.close();
          },
        };
      } catch (e) {
        if (e.name === 'AbortError') {
          return null;
        }
      }
    }

    return { name: q.name || 'download', write: (b) => download(q.name || 'download', b) };
  }

  const i = document.createElement('input');
  i.type = 'file';
  i.multiple = q.kind === 'multiple';
  // "*.png"; "*.*" and the like: every file
  const ext = q.filters.flatMap((f) => f.extensions).map((e) => (/^\*(\.[^.*?\s]+)$/.exec(e) || [])[1]);
  if (ext.length && ext.every(Boolean)) {
    i.accept = ext.join(',');
  }

  const files = await new Promise((ok) => {
    i.onchange = () => ok([...i.files]);
    i.oncancel = () => ok([]);
    i.click();
  });

  return Promise.all(
    files.map(async (f) => ({
      name: f.name,
      date: f.lastModified,
      bytes: new Uint8Array(await f.arrayBuffer()),
    })),
  );
}

export async function start(canvas, o) {
  const log = o.log || ((s) => console.log(s));
  // a Flash text field got or lost the focus (below)
  let textInput = () => {};

  const player = Object.assign(o.player || {}, {
    canvas,
    frames: 0,
    busyMs: 0,
    ready: false,
    error: null,
    running: true,
  });

  // the Settings panel (airsettings.js) starts its own player with the same module and tables //
  // o.player: an object to fill (tests watch it before start returns)
  player.startOpts = o;

  // wmode=transparent: the page shows through
  const P = o.params || {};
  const clear = /^\s*transparent\s*$/i.test(P.wmode || '');

  const gl = canvas.getContext('webgl2', {
    antialias: false,
    depth: false,
    stencil: false,
    alpha: clear,
    preserveDrawingBuffer: !!o.test,
  });

  if (!gl) {
    throw new Error('WebGL2 is not available');
  }

  player.gl = gl;
  let swf = o.swf instanceof Uint8Array ? o.swf : new Uint8Array(o.swf);
  const swfUrl = o.swfUrl || location.href;

  const name = (o.name || swfUrl.split(/[?#]/)[0].split('/').pop() || 'movie.swf').replace(/[^\w.\-]/g, '_');

  // the drawing buffer is the stage's CSS size times the device pixel ratio, set once at the start: the
  // player then reallocates its drawable on resizes, and setting canvas.width again would clear the
  // screen until the next frame
  const dpr = o.dpr || window.devicePixelRatio || 1;
  let placed = false;
  let fs = false;

  const place = () => {
    const [w, h] = fs && !o.fullscreenElement ? [window.innerWidth, window.innerHeight] : o.size();
    canvas.style.width = w + 'px';
    canvas.style.height = h + 'px';
    if (!placed) {
      canvas.width = Math.round(w * dpr);
      canvas.height = Math.round(h * dpr);
      placed = true;
    }

    return [w, h, dpr];
  };

  // Stage.displayState (plat/fullscreen.c): the browser's full screen, on o.fullscreenElement (it then
  // gives the size) or the canvas. The movie is in full screen at once; it is told when the browser
  // refuses or the visitor leaves (Esc).
  const fsTarget = o.fullscreenElement || canvas;

  const fsNow = () =>
    (fsTarget.getRootNode().fullscreenElement ||
      document.fullscreenElement ||
      document.webkitFullscreenElement) === fsTarget;

  const fsLeft = () => {
    fs = false;
    if (player.running && !player.error) {
      host.cmd('fullscreen', 0);
    }

    if (!o.fullscreenElement) {
      player.resize();
    }
  };

  const fullscreen = (on) => {
    if (o.projector) {
      return;
    } // tests: nobody clicked

    if (on) {
      const ask = fsTarget.requestFullscreen || fsTarget.webkitRequestFullscreen;
      Promise.resolve()
        .then(() => {
          if (!ask) {
            throw new Error('no full screen here');
          }

          return ask.call(fsTarget);
        })
        .then(
          () => {
            if (!host.fullscreen()) {
              return leave();
            }

            fs = true;
            host.cmd('fullscreen', 2);
            if (!o.fullscreenElement) {
              player.resize();
            }
          },
          (e) => {
            log('[fullscreen] ' + e.message);
            fsLeft();
          },
        );
    } else {
      leave();
    }
  };

  const leave = () => {
    if (fsNow()) {
      (document.exitFullscreen || document.webkitExitFullscreen).call(document);
    }
  };

  // fscommand(name, args): the page's function <id>_DoFSCommand, as Flash Player does; the projector
  // itself knows "quit"
  const fscommand = (name, args, projector) => {
    if (projector) {
      if (name.toLowerCase() === 'quit') {
        player.quit = true;
      }

      return;
    }

    setTimeout(() => {
      const f = o.onFSCommand || (o.objectId && window[o.objectId + '_DoFSCommand']);
      if (typeof f === 'function') {
        f(name, args);
      }
    }, 0);
  };

  const screen0 = place();
  player.dpr = dpr;
  const m2d = document.createElement('canvas').getContext('2d');

  const base =
    P.base === '.' || !P.base
      ? P.base
      : new URL(String(P.base).replace(/\/?$/, '/'), o.baseUrl || swfUrl).href;

  const host = (player.host = makeAIRHost({
    swfAgain: o.swfAgain && (() => fetchSyncBytes(o.swfAgain)),
    gl,
    canvas,
    sigs: o.sigs,
    log,
    screen: screen0,
    // a file next to the SWF loaded by a relative URL
    fetchSync:
      o.fetchSync ||
      ((rel) => {
        try {
          return fetchSyncBytes(new URL(rel, swfUrl).href);
        } catch (e) {
          return null;
        }
      }),
    fontTables: makeFontTables(o.assets || location.href, log, o.fontLog, o.fonts, o.assetSync),
    textWidth: (font, size, s) => {
      m2d.font = `${size}px ${font || 'sans-serif'}`;
      return m2d.measureText(s).width;
    },
    eiTarget: o.eiTarget || player,
    objectId: o.objectId,
    flashVars: o.flashVars || '',
    lcTrace: o.lcTrace,
    trace: o.trace,
    traceN: o.traceN || 3,
    jitTrace: o.jitTrace || 0,
    jit: o.jit !== false,
    hwVideo:
      o.hwVideo === undefined && FlashSettings && FlashSettings.playerSetting('safefullscreen')
        ? false
        : o.hwVideo,
    vfsTrace: o.vfsTrace,
    asTrace: o.asTrace,
    verbose: o.verbose,
    textInput: (on) => textInput(on),
    openURL:
      o.openURL ||
      (o.confirmURL
        ? (u, ...a) => {
            if (window.confirm('This Flash movie wants to open\n' + u)) {
              navigate(u, ...a);
            }
          }
        : navigate),
    socketProxy: o.socketProxy,
    workers: o.workers,
    rewriteUrl: o.rewriteUrl,
    fetch: o.fetch,
    compile: o.compile,
    scriptStuck: o.scriptStuck,
    pageParam: (k) =>
      [
        o.pageUrl || location.href,
        topUrl(),
        o.allowScriptAccess,
        o.allowNetworking,
        o.projector ? 'true' : o.allowFullScreen,
        o.projector ? 'true' : o.allowFullScreenInteractive,
        o.projector ? 'true' : '',
        P.scale,
        P.salign,
        P.bgcolor,
        P.menu,
        P.wmode,
        base === '.' ? '' : base || o.baseUrl,
        base === '.' ? '' : base,
        P.play,
        P.loop,
        o.quality,
        P.forceScale ? '1' : '',
        P.forceAlign ? '1' : '',
        o.scriptSeconds,
        o.playerVersion,
      ].map((v) => (v === undefined || v === null ? '' : String(v)))[k],
    fullscreen: (on) => fullscreen(on),
    fscommand,
    store:
      o.store === undefined
        ? (() => {
            try {
              return window.localStorage;
            } catch (e) {
              return null;
            }
          })()
        : o.store,
    storeKey: swfUrl.split(/[?#]/)[0],
    swfUrl: o.appSandbox ? undefined : swfUrl,
    // the movie's web address (plat/sandbox.c); o.appSandbox: keep AIR's app:/ (the Settings movie)
    swfName: name,
    storageLimit: o.storageLimit || ((u) => (FlashSettings ? FlashSettings.limitBytes(u) : 100 * 1024)),
    storageRequest:
      o.storageRequest ||
      ((r) => {
        if (FlashSettings && FlashSettings.requestStorage) {
          FlashSettings.requestStorage(player, r);
        } else {
          r.answer(false);
        }
      }),
    privacy: o.privacy || (() => (FlashSettings ? FlashSettings.privacy(swfUrl) : 'ask')),
    askPrivacy:
      o.privacyRequest ||
      ((answer) => {
        if (FlashSettings && FlashSettings.requestPrivacy && !player.stopped) {
          FlashSettings.requestPrivacy(player, answer);
        } else {
          answer(false);
        }
      }),
    capturePrompt: o.capturePrompt,
    setting: (k) => (FlashSettings ? FlashSettings.playerSetting(k) : undefined),
    // Security.showSettings()
    showSettings: (panel) => {
      if (FlashSettings && !player.stopped) {
        FlashSettings.show(player, panel);
      }
    },
    saveFile: download,
    fileDialog: o.fileDialog || fileDialog,
  }));

  // the page's cameras and microphones, looked up while the player compiles
  const devices = host.captureReady();

  const inst =
    o.wasm instanceof WebAssembly.Module
      ? await WebAssembly.instantiate(o.wasm, host.imports)
      : (await WebAssembly.instantiate(o.wasm, host.imports)).instance;

  host.attach(inst);
  player.exports = inst.exports;
  if (o.glLog) {
    host.stats().log = [];
  }

  host.bundle(name, swf);
  swf = null;
  if (o.swfAgain) {
    o.swf = null;
  }

  await devices;
  log('main -> ' + host.boot());
  player.ready = true;
  if (o.volume !== undefined) {
    host.setVolume(o.volume);
  }

  // Print...: the picture on the stage, on a page of its own (its pixels can only be read in the frame
  // that drew them)
  let wantPrint = 0;

  const printPicture = () => {
    const f = document.createElement('iframe');
    const url = canvas.toDataURL();

    f.style.cssText = 'position:fixed;width:0;height:0;border:0;visibility:hidden';
    f.srcdoc =
      '<!doctype html><style>@page{margin:1cm}body{margin:0}img{max-width:100%;max-height:100vh}</style><img>';
    document.body.appendChild(f);
    f.onload = async () => {
      const w = f.contentWindow;
      const i = w.document.querySelector('img');

      i.src = url;
      try {
        await i.decode();
      } catch (e) {
        /* prints what there is */
      }

      w.onafterprint = () => f.remove();
      w.focus();
      w.print();
    };
  };

  const turn = (few) => {
    if (o.frameRate && player.exports.air_page_rate) {
      player.exports.air_page_rate(+o.frameRate);
    }

    if (pads) {
      pads();
    }

    return host.frame(few);
  };

  let pads = null;

  const loop = () => {
    if (!player.running) {
      return;
    }

    const next = () => {
      drawn = performance.now();
      player.frames++;
      if (o.onFrame) {
        o.onFrame();
      }

      if (wantPrint && --wantPrint <= 0) {
        printPicture();
      }

      if (player.quit) {
        player.stop();
      } else {
        requestAnimationFrame(loop);
      }
    };

    try {
      const t = performance.now();
      const r = turn();

      player.busyMs += performance.now() - t;
      if (r && r.then) {
        r.then(next, died);
      } else {
        next();
      }
    } catch (e) {
      // a promise when there are workers
      died(e);
    }
  };

  // A hidden page (another tab, a minimised or covered window, a frame scrolled away) gets no animation
  // frames, but a movie plays on there in Flash Player: browsers drove a hidden plugin about every 100
  // ms, so that its sound would not break up. Here the sound drives it, each buffer that has been heard,
  // whose events come on time; without sound a timer does.
  let drawn = performance.now();
  let beating = false;

  const beat = () => {
    const t = performance.now();
    const idle = t - drawn;

    if (!player.running || beating || idle < 60) {
      return;
    }

    const full = idle >= 100;

    const done = () => {
      beating = false;
      if (full) {
        drawn = performance.now();
        player.frames++;
      }

      if (player.quit) {
        player.stop();
      }
    };

    beating = true;
    try {
      const r = turn(!full);
      player.busyMs += performance.now() - t;
      if (r && r.then) {
        r.then(done, (e) => {
          beating = false;
          died(e);
        });
      } else {
        done();
      }
    } catch (e) {
      beating = false;
      died(e);
    }
  };

  host.setOnSound(beat);
  const beats = setInterval(beat, 500);
  (player._off || (player._off = [])).push(() => clearInterval(beats));

  const died = (e) => {
    if (!player.running) {
      return;
    }

    {
      player.error = e.message;
      log('stopped: ' + e.message);
      if (o.stack && e.stack) {
        log(
          e.stack
            .split('\n')
            .slice(0, o.stack > 1 ? o.stack : 24)
            .join('\n'),
        );
      }

      host.lastMessages();
      if (o.onError) {
        o.onError(e);
      }
    }
  };

  // ---- input
  const on = (t, ev, f, opt) => {
    t.addEventListener(ev, f, opt);
    (player._off || (player._off = [])).push(() => t.removeEventListener(ev, f, opt));
  };

  for (const ev of ['fullscreenchange', 'webkitfullscreenchange']) {
    on(document, ev, () => {
      if (fs && !fsNow()) {
        fsLeft();
      }
    });
  }

  const keys = o.keys || window;

  // the keys the movie was told are down: physical key -> [key, location, keyCode]. Matched by the
  // physical key, since the character can change while it is held (Shift let go first); auto-repeat
  // sends more downs, as on the desktop player
  const held = new Map();
  const phys = (e) => e.code || e.key;

  // the Settings panel is modal: while it is up, only its own player gets keys (it sits beside the
  // canvas, in the element's shadow root under <reflashed-player>)
  const modal = () => {
    const rt = canvas.getRootNode();
    const m = (rt.getElementById ? rt : document).getElementById('flash-settings-host');

    return !!m && !(keys !== window && m.contains(keys));
  };

  // while the context menu is open the movie keeps running but gets no keys or mouse events, as on the
  // desktop player (only the releases of what was already down) the input method's window opens by the
  // text
  const imeAt = (e) => {
    ime.style.left = e.clientX + 'px';
    ime.style.top = e.clientY + 'px';
  };

  let menuOpen = false;
  const buttons = new Set();
  const isMac = /^Mac/.test(navigator.platform || '');

  // An input method (Chinese, Japanese, accents on a Mac) and a phone's keyboard only work on an
  // editable element, so an invisible one takes the keyboard focus from the canvas while a Flash text
  // field has the movie's (UITextField in objc/fw/UIKit2.m). Keys go to the movie from there too; only
  // text that no key brought is read from it.
  const ime = document.createElement('textarea');
  const refocus = () => (imeOn ? ime : canvas).focus({ preventScroll: true });

  let imeOn = false;
  ime.style.cssText =
    'position:fixed;left:0;top:0;width:1px;height:1em;padding:0;border:0;outline:0;resize:none;opacity:0;font-size:16px;pointer-events:none;z-index:-1';
  for (const a of ['autocapitalize', 'autocomplete', 'autocorrect']) {
    ime.setAttribute(a, 'off');
  }

  ime.spellcheck = false;
  ime.tabIndex = -1;
  ime.setAttribute('aria-hidden', 'true');

  const here = () => {
    const r = canvas.getRootNode();
    return (
      r.activeElement === canvas ||
      r.activeElement === ime ||
      (keys === window && (document.activeElement === document.body || !document.activeElement))
    );
  };

  // something for a phone's Backspace to take
  const imeReset = () => {
    ime.value = '  ';
    ime.setSelectionRange(2, 2);
  };

  textInput = (on) => {
    if (on === imeOn || player.stopped) {
      return;
    }

    const mine = here();
    imeOn = on;
    if (on) {
      if (!ime.isConnected && canvas.parentNode) {
        canvas.parentNode.appendChild(ime);
        (player._off || (player._off = [])).push(() => ime.remove());
      }

      imeReset();
    }

    if (mine) {
      refocus();
    }
  };

  const tap = (k) => {
    host.key(true, k, 0);
    host.key(false, k, 0);
  };

  // Android's keyboards compose every word: show it as it is typed; an input method for the desktop
  // shows its own window
  const live = /Android/.test(navigator.userAgent);
  let shown = '';

  const compose = (t) => {
    let i = 0;
    while (i < shown.length && shown[i] === t[i]) {
      i++;
    }

    for (let j = shown.length; j > i; j--) {
      tap('Backspace');
    }

    host.text(t.slice(i));
    shown = t;
  };

  on(ime, 'compositionstart', () => {
    shown = '';
  });
  on(ime, 'compositionupdate', (e) => {
    if (live) {
      compose(e.data || '');
    }
  });
  on(ime, 'compositionend', (e) => {
    if (live) {
      compose(e.data || '');
    } else if (e.data) {
      host.text(e.data);
    }

    shown = '';
    setTimeout(imeReset);
  });
  on(ime, 'input', (e) => {
    if (e.isComposing || /Composition/.test(e.inputType)) {
      return;
    }

    if (e.inputType === 'deleteContentBackward') {
      tap('Backspace');
    } else if (/^insert(LineBreak|Paragraph)$/.test(e.inputType)) {
      tap('Enter');
    } else if (e.data) {
      host.text(e.data);
    }

    imeReset();
  });

  const mods = (e) =>
    (e.getModifierState && e.getModifierState('AltGraph') ? 0 : (e.ctrlKey ? 2 : 0) | (e.altKey ? 4 : 0)) |
    (e.shiftKey ? 1 : 0);

  const targets = keys === window ? [window] : [keys, ime];

  const onKeys = (ev, f) => {
    for (const t of targets) {
      on(t, ev, f);
    }
  };

  onKeys('keydown', (e) => {
    if (menuOpen || modal() || e.isComposing) {
      return;
    }

    // the browser's own Paste must run (the text comes with its event); Command+A/C/V/X on a Mac are the
    // player's Control
    const edit = /^[acvx]$/i.test(e.key);
    const paste = (e.ctrlKey || e.metaKey) && /^v$/i.test(e.key);

    if (e.metaKey) {
      if (edit && isMac) {
        host.key(true, e.key, 2);
        host.key(false, e.key, 2);
        if (!paste) {
          e.preventDefault();
        }
      }

      return;
    }

    if (e.keyCode) {
      host.keyState(e.keyCode, true);
    }

    if (e.getModifierState) {
      for (const [c, n] of [
        [20, 'CapsLock'],
        [144, 'NumLock'],
        [145, 'ScrollLock'],
      ]) {
        host.lockState(c, e.getModifierState(n));
      }
    }

    if (host.key(true, e.key, mods(e), e.location, e.keyCode)) {
      held.set(phys(e), [e.key, e.location, e.keyCode]);
    }

    // the input method goes on with a dead key
    if (held.has(phys(e)) && !paste && !(e.key === 'Dead' && e.target === ime)) {
      e.preventDefault();
    }
  });
  for (const t of keys === window ? [document] : targets) {
    on(t, 'paste', (e) => {
      const t = e.clipboardData && e.clipboardData.getData('text/plain');
      if (t && !modal()) {
        host.setClipboard(t);
        e.preventDefault();
      }
    });
  }

  onKeys('keyup', (e) => {
    if (e.keyCode) {
      host.keyState(e.keyCode, false);
    }

    const h = held.get(phys(e));
    if (h) {
      held.delete(phys(e));
      if (!host.key(false, e.key, mods(e), h[1], e.keyCode || h[2])) {
        host.key(false, h[0], mods(e), h[1], h[2]);
      }

      e.preventDefault();
    }
  });
  // a key that no keyboard sent: a pad's button, or a page's own controls (player.press)
  player.press = (down, key, code) => {
    if (player.stopped || menuOpen || modal()) {
      return;
    }

    key = key || keyName(code);
    if (code) {
      host.keyState(code, down);
    }

    if (key && host.key(down, key, 0, code > 95 && code < 106 ? 3 : 0, code || 0)) {
      const id = 'press' + (code || key);
      if (down) {
        held.set(id, [key, 0, code]);
      } else {
        held.delete(id);
      }
    }
  };

  if (o.gamepad && navigator.getGamepads) {
    const BUTTONS = [
      'south',
      'east',
      'west',
      'north',
      'left-trigger',
      'right-trigger',
      'left-trigger-2',
      'right-trigger-2',
      'select',
      'start',
      ,
      ,
      'dpad-up',
      'dpad-down',
      'dpad-left',
      'dpad-right',
    ];

    const on = new Map();

    pads = () => {
      let list;
      // the page's permissions policy
      try {
        list = navigator.getGamepads();
      } catch (e) {
        pads = null;
        return;
      }

      for (const [i, n] of BUTTONS.entries()) {
        const code = +o.gamepad[n];
        if (!code) {
          continue;
        }

        const down = document.hasFocus() && [...list].some((p) => p && p.buttons[i] && p.buttons[i].pressed);

        if (down !== !!on.get(n)) {
          on.set(n, down);
          player.press(down, '', code);
        }
      }
    };
  }

  // the focus: the page's window has it when the movie takes the whole page's keys, else the movie's
  // element. Losing it releases what was held, and the movie hears deactivate and activate (many games
  // pause on them); the player's own menu and Settings panel do not count as elsewhere
  let active = true;

  const focus = (now) => {
    if (!now) {
      host.keyState(null, false);
      for (const h of held.values()) {
        host.key(false, h[0], 0, h[1], h[2]);
      }

      held.clear();
      if (menuOpen || modal()) {
        return;
      }
    }

    if (now !== active) {
      active = now;
      host.focus(now);
    }
  };

  onKeys('blur', (e) => {
    if (
      e.target === window ||
      e.relatedTarget === null ||
      (e.relatedTarget !== canvas && e.relatedTarget !== ime)
    ) {
      focus(false);
    }
  });
  onKeys('focus', () => focus(true));

  // mouse and touch -> canvas drawing-buffer pixels; a touch drives the left button as on AIR for iOS
  // (view coordinates are drawing-buffer pixels: with devicePixelRatio > 1 the app runs at AIR's "high"
  // display resolution, as on a Retina iPad, so the stage gets the full pixel size and draws sharp)
  const pos = (e) => {
    const r = canvas.getBoundingClientRect();
    const [w, h] = o.size();

    return [((e.clientX - r.left) * w * dpr) / r.width, ((e.clientY - r.top) * h * dpr) / r.height];
  };

  const BTN = { 0: [1, 2], 1: [5, 6], 2: [3, 4] };
  // double and triple clicks: presses of one button close in time and place (as in Windows, 500 ms and 4
  // pixels)
  let click = { n: 0, t: 0, x: 0, y: 0, b: -1 };

  const press = (e) => {
    const near =
      e.button === click.b &&
      e.timeStamp - click.t < 500 &&
      Math.abs(e.clientX - click.x) <= 4 &&
      Math.abs(e.clientY - click.y) <= 4;

    click = { n: near ? (click.n % 3) + 1 : 1, t: e.timeStamp, x: e.clientX, y: e.clientY, b: e.button };
  };

  on(canvas, 'pointerdown', (e) => {
    const b = BTN[e.button];
    if (!b || menuOpen) {
      return;
    }

    buttons.add(e.button);
    canvas.setPointerCapture(e.pointerId);
    const [px, py] = pos(e);
    host.mouse(0, px, py, e.buttons);
    press(e);

    const cx = e.clientX;
    const cy = e.clientY;

    host.mouse(
      b[0],
      px,
      py,
      e.buttons | (click.n << 8),
      e.button === 2 && o.menu !== false
        ? (m) => {
            if (m) {
              showMenu(m, cx, cy);
            }
          }
        : undefined,
    );
    imeAt(e);
    refocus();
    e.preventDefault();
  });
  // leaving: the movie hears it once (Event.MOUSE_LEAVE, mouseOut), also in the middle of a drag, whose
  // moves go on out there; a lifted finger does not leave
  let inside = false;

  const mouseGone = (e) => {
    if (inside && e.pointerType !== 'touch') {
      inside = false;
      host.mouse(8, 0, 0, 0);
    }
  };

  on(canvas, 'pointermove', (e) => {
    if (menuOpen) {
      return;
    }

    const [px, py] = pos(e);
    const [w, h] = o.size();

    host.mouse(0, px, py, e.buttons);
    if (px < 0 || py < 0 || px >= w * dpr || py >= h * dpr) {
      mouseGone(e);
    } else {
      inside = true;
    }
  });
  on(canvas, 'pointerleave', (e) => {
    if (!menuOpen) {
      mouseGone(e);
    }
  });
  on(canvas, 'pointerup', (e) => {
    const b = BTN[e.button];
    if (!b || !buttons.delete(e.button)) {
      return;
    }

    const [px, py] = pos(e);
    host.mouse(b[1], px, py, e.buttons | ((click.n || 1) << 8));
    e.preventDefault();
  });
  on(canvas, 'contextmenu', (e) => e.preventDefault());
  canvas.style.webkitUserSelect = canvas.style.userSelect = 'none';
  // dragging or double-clicking in the movie selects nothing of the page
  on(canvas, 'mousedown', (e) => e.preventDefault());
  // the wheel: Flash's delta is in lines, up positive (3 a notch, as on Windows); the page does not
  // scroll under the movie
  let wheelAcc = 0;
  on(
    canvas,
    'wheel',
    (e) => {
      if (o.wheel !== 'page') {
        e.preventDefault();
      }

      if (menuOpen) {
        return;
      }

      wheelAcc += e.deltaMode === 1 ? -e.deltaY : e.deltaMode === 2 ? -e.deltaY * 30 : -e.deltaY / 33.3;
      const d = Math.trunc(wheelAcc);
      if (!d) {
        return;
      }

      wheelAcc -= d;
      const [px, py] = pos(e);
      host.mouse(0, px, py, e.buttons);
      host.mouse(7, px, py, d);
    },
    { passive: false },
  );

  // Flash Player's context menu (web/ctxmenu.js draws it): the movie's own items first, then the
  // built-in ones its ContextMenu leaves on (all of them when it has none), then Settings and About.
  // Zoom, Quality, Play, Loop, Rewind, Forward and Back run in the player (plat/extif.c air_player_cmd);
  // a custom item sends the movie its ContextMenuEvent.MENU_ITEM_SELECT.
  const menuState = (player.menuState = {
    quality: { autolow: 'low', autohigh: 'high' }[o.quality] || o.quality || 'high',
  });

  const showMenu = async (m, cx, cy) => {
    const CM = contextMenu;
    if (!CM) {
      return;
    }

    // ScriptThread +96: the root timeline's frame count
    const items = [];

    const line = () => {
      const l = items[items.length - 1];
      if (l && !l.divider && !l.line) {
        l.divider = true;
      } else {
        items.push({ line: true });
      }
    };

    const bi = m.builtins;
    const st = host.cmd('state');
    const frames = host.cmd(100 + 24) || 1;

    // the focused text field's Edit menu (Flash Player for Windows leaves the movie's own items out of
    // it)
    const edit = !!m.edit;
    const sys = navigator.clipboard && navigator.clipboard.readText;

    if (edit) {
      ['Cut', 'Copy', 'Paste', 'Delete', 'Select All'].forEach((label, i) =>
        items.push({
          id: 'edit:' + i,
          label,
          divider: i > 2,
          enabled: !!((m.edit >> i) & 1) && (i !== 2 || !!sys || !!host.getClipboard()),
        }),
      );
    } else {
      for (const c of m.items) {
        if (c.separator && items.length) {
          line();
        }

        items.push({ id: 'item:' + c.index, label: c.caption, enabled: c.enabled });
      }
    }

    if (items.length) {
      line();
    }

    // which groups a separator goes between depends on the switches alone
    // (CorePlayer::AddBuiltInMenuItems): with Zoom, Quality and Print off, a movie of one frame has a
    // line and nothing above it, as in Flash Player +76: the current frame, from 0
    const zoom = bi & 2;
    const quality = bi & 4;
    const run = bi & 24;
    const step = bi & 96;
    const at = host.cmd(100 + 19);

    if (!edit) {
      if (zoom) {
        items.push(
          { id: 'zoomIn', label: 'Zoom In' },
          { id: 'zoomOut', label: 'Zoom Out', enabled: st.zoomed },
          { id: 'zoom100', label: '100%', check: true, checked: st.at100 },
          { id: 'showAll', label: 'Show All', check: true, checked: !st.zoomed && !st.at100 },
        );
      }

      if (zoom && quality) {
        line();
      }

      if (quality) {
        items.push({
          id: 'q',
          label: 'Quality',
          children: ['low', 'medium', 'high'].map((k) => ({
            id: 'q:' + k,
            group: 'q',
            checked: menuState.quality === k,
            label: k[0].toUpperCase() + k.slice(1),
          })),
        });
      }

      if (frames > 1) {
        if (run && (zoom || quality)) {
          line();
        }

        if (bi & 8) {
          items.push({ id: 'play', label: 'Play', check: true, checked: st.playing });
        }

        if (bi & 16) {
          items.push({ id: 'loop', label: 'Loop', check: true, checked: st.loop });
        }

        if (step && (zoom || quality || run)) {
          line();
        }

        if (bi & 32) {
          items.push({ id: 'rewind', label: 'Rewind', enabled: at > 0 });
        }

        if (bi & 64) {
          items.push(
            { id: 'forward', label: 'Forward', enabled: at < frames - 1 },
            { id: 'back', label: 'Back', enabled: at > 0 },
          );
        }
      }

      if (bi & 128) {
        if (bi & 126) {
          line();
        }

        items.push({ id: 'print', label: 'Print...' });
      }

      if (bi & 254) {
        line();
      }
    }

    items.push(
      {
        id: 'settings',
        label: 'Settings...',
        enabled: !FlashSettings || FlashSettings.canDisplay(player),
      },
      { id: 'global', label: 'Global Settings...' },
      { id: 'about', label: 'About Reflashed...' },
    );
    player.menu = items.filter((i) => i.id).map((i) => i.id);
    menuOpen = true;

    const it = await CM.show(cx, cy, items).finally(() => {
      menuOpen = false;
    });

    canvas.dataset.menu = it ? it.id : 'cancel';
    if (!it) {
      return;
    }

    const id = it.id;
    if (id.startsWith('item:')) {
      host.cmd('item', +id.slice(5));
    } else if (id.startsWith('q:')) {
      menuState.quality = id.slice(2);
      host.cmd('quality', menuState.quality);
    } else if (id === 'edit:2') {
      // the system clipboard when the browser lets us read it, else what was last copied here
      try {
        if (sys) {
          const t = await navigator.clipboard.readText();
          if (t) {
            host.setClipboard(t);
          }
        }
      } catch (e) {
        /* refused */
      }

      host.cmd('edit', 2);
      refocus();
    } else if (id.startsWith('edit:')) {
      host.cmd('edit', +id.slice(5));
      refocus();
    } else if (id === 'print') {
      wantPrint = 3;
      player.resize();
    } // the resize redraws a still movie
    else if (id === 'settings' || (id === 'global' && o.globalSettings)) {
      if (FlashSettings) {
        FlashSettings.show(player, id === 'global' ? 4 : -1);
      }
    }
    // Windows lets the chosen item fade away before the window opens: 10 pictures of the recording
    // (NOTES, Session 92)
    else if (id === 'global' || id === 'about') {
      setTimeout(() => {
        if (FlashSettings && !player.stopped) {
          if (id === 'about') {
            FlashSettings.about(player);
          } else {
            FlashSettings.show(player, 4);
          }
        }
      }, 320);
    } else {
      host.cmd(id);
    }
  };

  player.menuAt = (cx, cy, m) => showMenu(m, cx, cy);
  player.cmd = (n, a) => host.cmd(n, a);
  player.call = (op, a) => host.pageCall(op, a);
  player.setVolume = (v) => host.setVolume(v);
  canvas.style.touchAction = 'none';
  canvas.tabIndex = 0;
  // after the stage's CSS size (o.size()) changed
  player.resize = () => host.resize(...place());
  // stop for good: input, sound and the WebGL context go (a page that loads movie after movie keeps
  // under the browser's limit of live contexts); the instance is freed when nothing references the
  // player any more
  player.stop = () => {
    if (player.stopped) {
      return;
    }

    player.running = false;
    player.stopped = true;
    if (FlashSettings && FlashSettings.closeFor) {
      FlashSettings.closeFor(player);
    }

    for (const f of player._off || []) {
      f();
    }

    player._off = [];
    try {
      host.close();
    } catch (e) {
      /* closed */
    }

    // functions put over the context's own refer to the player
    for (const k of Object.keys(gl)) {
      delete gl[k];
    }

    try {
      const lc = gl.getExtension('WEBGL_lose_context');
      if (lc) {
        lc.loseContext();
      }
    } catch (e) {
      /* gone */
    }
  };

  // the movie stands still (timers and sound included) until resume()
  player.pause = () => {
    player.running = false;
  };

  player.resume = () => {
    if (player.stopped || player.running) {
      return;
    }

    player.running = true;
    requestAnimationFrame(loop);
  };

  requestAnimationFrame(loop);
  return player;
}

// a tiny driver for Chromes too old for Playwright: launch(exe, args) -> { targets, attach, open, close }
const { spawn } = require('child_process'),
  fs = require('fs'),
  os = require('os'),
  path = require('path');
const sl = (ms) => new Promise((r) => setTimeout(r, ms));
exports.sl = sl;
exports.launch = async (exe, args) => {
  const prof = fs.mkdtempSync(path.join(os.tmpdir(), 'oldc-')),
    k = spawn(
      exe,
      [
        '--no-sandbox',
        '--no-first-run',
        '--no-default-browser-check',
        '--remote-debugging-port=0',
        '--user-data-dir=' + prof,
        ...args,
        'about:blank',
      ],
      { stdio: ['ignore', 'ignore', 'pipe'] },
    );
  let err = '';
  const port = await new Promise((ok, no) => {
    k.stderr.on('data', (d) => {
      err += d;
      const m = /DevTools listening on ws:\/\/[^:]+:(\d+)/.exec(err);
      if (m) {
        clearTimeout(late);
        ok(m[1]);
      }
    });
    k.on('exit', () => no(new Error('exit ' + err.slice(-300))));
    const late = setTimeout(() => {
      k.kill();
      no(
        new Error(
          'no port ' +
            err
              .split('\n')
              .filter((l) => /Extension error/.test(l))
              .join('|'),
        ),
      );
    }, 9000);
  });
  const J = async (p, o) => (await fetch(`http://127.0.0.1:${port}/json${p}`, o)).json(),
    socks = [];
  const attach = async (t) => {
    const w = new WebSocket(t.webSocketDebuggerUrl);
    socks.push(w);
    await new Promise((ok, no) => {
      w.onopen = ok;
      w.onerror = no;
    });
    let n = 0;
    const wait = new Map(),
      logs = [];
    w.onmessage = (e) => {
      const m = JSON.parse(e.data);
      if (m.id) {
        (wait.get(m.id) || (() => {}))(m);
        wait.delete(m.id);
      } else if (m.method === 'Runtime.exceptionThrown')
        logs.push((m.params.exceptionDetails.exception || {}).description || m.params.exceptionDetails.text);
      else if (m.method === 'Runtime.consoleAPICalled')
        logs.push(m.params.args.map((a) => a.value || a.description).join(' '));
      else if (m.method === 'Log.entryAdded') logs.push(m.params.entry.text);
    };
    const send = (method, params = {}) =>
      new Promise((ok, no) => {
        wait.set(++n, ok);
        setTimeout(() => no(new Error('no answer to ' + method)), 6000);
        w.send(JSON.stringify({ id: n, method, params }));
      });
    await send('Runtime.enable');
    await send('Log.enable');
    const ev = async (f, ...a) => {
      const r = await send('Runtime.evaluate', {
        expression: typeof f === 'string' ? f : `(${f})(...${JSON.stringify(a)})`,
        awaitPromise: true,
        returnByValue: true,
        userGesture: false,
      });
      if (r.error) throw new Error(r.error.message);
      if (r.result.exceptionDetails)
        throw new Error(
          (r.result.exceptionDetails.exception || {}).description || r.result.exceptionDetails.text,
        );
      return r.result.result.value;
    };
    return { send, ev, logs, id: t.id, url: t.url };
  };
  const open = async (u) => {
    let t;
    try {
      t = await J('/new?about:blank');
    } catch (e) {
      t = await J('/new?about:blank', { method: 'PUT' });
    }
    const p = await attach(t);
    await p.send('Page.enable');
    await p.send('Page.navigate', { url: u });
    p.close = () => fetch(`http://127.0.0.1:${port}/json/close/${t.id}`);
    p.where = async () => (await J('/list')).find((x) => x.id === t.id).url;
    return p;
  };
  return {
    targets: () => J('/list'),
    attach,
    open,
    err: () => err,
    close: async () => {
      for (const w of socks) w.close();
      k.kill();
      await sl(500);
      fs.rmSync(prof, { recursive: true, force: true, maxRetries: 5 });
    },
  };
};

// The browser extension in Chromium: node tools/tests/extension/run.js <unpacked chrome dir> [RUFFLE=<dir with ruffle.js>] [SHOTS=<dir>]
const fs = require('fs'), path = require('path'), os = require('os');
const { chromium } = require('playwright');
const EXT = path.resolve(process.argv[2] || 'build/extension/chrome'), RUF = process.env.RUFFLE_JS, SHOTS = process.env.SHOTS;
let bad = 0; const check = (n, ok, more) => { if (!ok) bad++; console.log((ok ? 'ok   ' : 'FAIL ') + n + (more === undefined ? '' : ' ' + JSON.stringify(more))); };
(async () => {
  const site = await require('./pages.js').start(RUF), base = site.base;
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'fwx-'));
  const c = await chromium.launchPersistentContext(dir, { channel: 'chromium', headless: true, viewport: { width: 900, height: 640 }, args: ['--no-sandbox', '--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--autoplay-policy=no-user-gesture-required', `--disable-extensions-except=${EXT}`, `--load-extension=${EXT}`] });
  const sw = c.serviceWorkers()[0] || await c.waitForEvent('serviceworker'), id = new URL(sw.url()).host; await new Promise((ok) => setTimeout(ok, 1500));
  const open = async (u) => { const p = await c.newPage(); p.on('console', (m) => { if (process.env.V) console.log('   [page]', m.text().slice(0, 300)); }); p.on('pageerror', (e) => console.log('   [error]', e.message.slice(0, 300))); await p.goto(u); return p; };
  const runs = (p) => p.waitForFunction(() => { const m = document.getElementById('m'); return m && (m.state === 'running' || m.state === 'error'); }, null, { timeout: 60000 }).then(() => p.evaluate(() => document.getElementById('m').state + (document.getElementById('m').ov.matches('[hidden],.out') ? '' : ' ' + document.getElementById('m').ov.textContent)), () => 'timeout');
  const only = process.env.ONLY ? process.env.ONLY.split(',') : null, want = (n) => !only || only.includes(n);
  let p, s;
  if (want('plain')) { p = await open(base + '/plain'); s = await runs(p); check('an <embed> plays', s === 'running', s);
    check('scripts see Flash', /32/.test(await p.evaluate(() => window.saw || ''))); await p.waitForTimeout(500); check('TotalFrames', await p.evaluate(() => document.getElementById('m').TotalFrames()) > 0);
    if (SHOTS) await p.screenshot({ path: SHOTS + '/plain.png' }); await p.close(); }
  if (want('csp')) { p = await open(base + '/csp'); s = await runs(p); check('strict Content-Security-Policy', s === 'running', s); await p.waitForTimeout(3000);
    check('its JIT works', await p.evaluate(() => { const h = document.getElementById('m').instance; return h ? h.player.error : 'none'; }) === null); if (SHOTS) await p.screenshot({ path: SHOTS + '/csp.png' }); await p.close(); }
  if (want('cross')) { p = await open(base + '/cross'); s = await runs(p); check('a movie from another site, no CORS headers', s === 'running', s); await p.close(); }
  if (want('late')) { p = await open(base + '/late'); s = await runs(p); check('added by a script later', s === 'running', s); await p.close(); }
  // in a browser that wants a click before sound: a hidden movie for scripts starts, the visible one waits
  if (want('helper')) { p = await c.newPage(); await p.addInitScript(() => { Object.defineProperty(navigator, 'userActivation', { value: null }); Object.defineProperty(navigator, 'getAutoplayPolicy', { value: () => 'disallowed' }); }); await p.goto(base + '/helper'); s = await runs(p); await p.waitForTimeout(1500);
    check('a hidden helper movie needs no click', s === 'running', s); s = await p.evaluate(() => document.getElementById('n').state); check('a visible one does', s === 'ready', s); await p.close(); }
  if (RUF && want('ruffle')) { p = await open(base + '/ruffle'); s = await runs(p); check("the site's own Ruffle stands back", s === 'running' && await p.evaluate(() => !document.querySelector('ruffle-embed,ruffle-object,ruffle-player') && document.querySelectorAll('reflashed-player').length === 1), s); await p.close(); }
  if (RUF && want('ruffleapi')) { p = await open(base + '/ruffleapi'); s = await runs(p); check("Ruffle's JavaScript API", s === 'running' && await p.evaluate(() => document.getElementById('m').localName) === 'reflashed-player', s); await p.close(); }
  if (want('address')) { p = await c.newPage(); await p.goto(base + '/pageapi.swf').catch(() => {}); await p.waitForTimeout(1000); check('a .swf address opens in the player', p.url().startsWith(`chrome-extension://${id}/player.html#`), p.url());
    const st = await p.waitForFunction(() => window.Reflashed && Reflashed.players[0] && /running|error/.test(Reflashed.players[0].state) && Reflashed.players[0].state, null, { timeout: 60000 }).then((h) => h.jsonValue(), () => 'timeout'); check('and runs', st === 'running', st); await p.waitForTimeout(500); if (SHOTS) await p.screenshot({ path: SHOTS + '/player.png' }); await p.close(); }
  if (want('off')) { await sw.evaluate(() => Settings.setSite('localhost', false)); await new Promise((ok) => setTimeout(ok, 500)); p = await open(base + '/plain'); await p.waitForTimeout(500); check('off on a site', await p.evaluate(() => !window.Reflashed && document.getElementById('m').localName === 'embed')); await p.close();
    await sw.evaluate(() => Settings.setSite('localhost', true)); await new Promise((ok) => setTimeout(ok, 500)); p = await open(base + '/plain'); check('and on again', await p.evaluate(() => !!window.Reflashed)); await p.close(); }
  if (want('user')) { await sw.evaluate(() => Settings.setOpt('volume', 0.25)); p = await open(base + '/plain'); await runs(p); check("the visitor's settings reach the player", await p.evaluate(() => document.getElementById('m').volume) === 0.25); await p.close(); await sw.evaluate(() => Settings.setOpt('volume')); }
  if (want('global')) { p = await open(base + '/plain'); await runs(p); await p.waitForTimeout(5200); const opts = () => c.pages().filter((x) => x.url().endsWith('/options.html')).length;
    await p.evaluate(() => FlashSettings.show(document.getElementById('m').instance.player, 4)); await p.waitForTimeout(700); check('Global Settings: not without a click', opts() === 0);
    await p.locator('#m').click({ button: 'right', position: { x: 60, y: 60 } }); await p.locator('.win7 [role=menuitem] >> text="Global Settings..."').first().click(); await p.waitForTimeout(1200); check("the menu's opens the extension's page", opts() === 1, c.pages().map((x) => x.url())); await p.close(); }
  for (const n of ['popup', 'options']) { p = await open(`chrome-extension://${id}/${n}.html`); await p.setViewportSize(n === 'popup' ? { width: 300, height: 330 } : { width: 900, height: 900 }); await p.waitForTimeout(300); if (SHOTS) await p.screenshot({ path: `${SHOTS}/${n}.png` }); await p.close(); }
  await c.close(); site.close(); fs.rmSync(dir, { recursive: true, force: true }); console.log(bad ? bad + ' failed' : 'all passed'); process.exit(bad ? 1 : 0);
})();

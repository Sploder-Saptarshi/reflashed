// The context menu against Flash Player 32's own (its projector's menus for the same movies, item by item): node tools/tests/menus.js [name...]
// The movies are made here: menuswf.py (ActionScript 2) and hx/Menus3.hx (ActionScript 3, skipped without haxe). menus.txt holds, for each
// movie and place of the right-click, the items: '|' a separator, '-' greyed, '*' checked. UPDATE=1 writes what the player shows now.
const { execFile, execFileSync } = require('child_process'),
  fs = require('fs'),
  os = require('os'),
  path = require('path');
const root = path.join(__dirname, '../..'),
  file = path.join(__dirname, 'menus.txt'),
  dir = fs.mkdtempSync(os.tmpdir() + '/menus-'),
  only = process.argv.slice(2);
execFileSync('python3', [path.join(__dirname, 'menuswf.py'), dir]);
let as3 = true;
try {
  for (let i = 0; i < 6; i++)
    execFileSync(
      'haxe',
      [
        '-swf',
        `${dir}/b${i}.swf`,
        '-swf-version',
        '11.8',
        '-cp',
        path.join(__dirname, 'hx'),
        '-main',
        'Menus3',
        '-D',
        'b' + i,
      ],
      { stdio: 'ignore' },
    );
} catch (e) {
  as3 = false;
  console.log('no haxe: the ActionScript 3 movies are skipped');
}
const cases = fs
    .readFileSync(file, 'utf8')
    .split('\n')
    .filter(Boolean)
    .map((l) => l.split('\t')),
  out = [];
let bad = 0,
  n = 0;
const one = (c, i) =>
  new Promise((ok) => {
    const [name, at, want, pick] = c;
    out[i] = c;
    if ((only.length && !only.includes(name)) || (!as3 && name[0] === 'b')) return ok();
    execFile(
      'node',
      [path.join(root, 'reflashed/web/airtest.js'), name + '.swf', `${dir}/${i}.png`],
      {
        cwd: path.join(root, 'reflashed/web'),
        timeout: 90000,
        env: { ...process.env, TESTDIR: dir, CLICK: at + ',right', WAIT: '500', MOUSEWAIT: '500' },
      },
      (e, so) => {
        const m = /^menu: (.*)$/m.exec(so || ''),
          got = m && m[1] !== 'null' ? JSON.parse(m[1]).join(' ; ') : 'none';
        n++;
        if (got !== want) {
          bad++;
          console.log(`FAIL ${name} at ${at}\n  want ${want}\n  got  ${got}`);
        }
        out[i] = [name, at, got];
        ok();
      },
    );
  });
(async () => {
  let k = 0;
  await Promise.all(
    [0, 1, 2, 3].map(async () => {
      while (k < cases.length) {
        const i = k++;
        await one(cases[i], i);
      }
    }),
  );
  if (process.env.UPDATE) fs.writeFileSync(file, out.map((c) => c.join('\t')).join('\n') + '\n');
  fs.rmSync(dir, { recursive: true });
  console.log(`menus: ${n - bad}/${n}`);
  process.exitCode = bad ? 1 : 0;
})();

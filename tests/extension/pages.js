// The pages the extension tests use: start(ruffleDir) -> { base, close() }; a second server is "another site", without CORS headers
const http = require('http'),
  fs = require('fs'),
  path = require('path');
const T = path.join(__dirname, '..'),
  FONTS = path.join(__dirname, '../../../reflashed/web/fonts');
let RUF = null;
const EMBED = '<embed id="m" src="/pageapi.swf" width="200" height="100" allowscriptaccess="always">',
  ST3D = '<embed id="m" src="/st3dtri60.swf" width="200" height="200">';
let other = 0;
const SPLASH = (on) =>
  `<body style="background:#456"><script>window.RufflePlayer={config:{polyfills:false,splashScreen:${on}}};window.seen=[];window.addEventListener("load",()=>{const p=RufflePlayer.newest().createPlayer();p.id="m";p.style.width="300px";p.style.height="200px";document.body.appendChild(p);p.ruffle().load({url:"/ruffleopt.swf",autoplay:"on"});` +
  `const look=()=>{const i=p.instance&&p.instance.player,b=getComputedStyle(p).backgroundColor==="rgba(0, 0, 0, 0)",f=p.shadowRoot.querySelector("iframe");if(i&&i.frames)return;const s=p.ov&&!p.ov.hidden?"screen":b&&(f||getComputedStyle(p.shadowRoot.querySelector(".stage")).opacity==="0")?"page":"box";if(!seen.includes(s))seen.push(s);requestAnimationFrame(look)};look()})</script>`;
const pages = {
  '/plain': [
    EMBED +
      '<script>window.saw=navigator.plugins["Shockwave Flash"]&&navigator.plugins["Shockwave Flash"].description</script>',
  ],
  '/csp': [
    ST3D,
    {
      'content-security-policy': "default-src 'none'; script-src 'self'; object-src 'self'; style-src 'none'",
    },
  ],
  '/ruffle': ['<script src="/ruffle/ruffle.js"></script>' + EMBED],
  '/ruffleapi': [
    '<div id="c"></div><script>window.RufflePlayer=window.RufflePlayer||{};window.RufflePlayer.config={autoplay:"on",salign:"tl"};window.addEventListener("load",()=>{const p=window.RufflePlayer.newest().createPlayer();p.id="m";p.style.width="200px";p.style.height="100px";document.getElementById("c").appendChild(p);p.ruffle().load({url:"/pageapi.swf",parameters:{a:"1"}})})</script><script src="/ruffle/ruffle.js"></script>',
  ],
  // as Newgrounds loads its movies; then every option that has an effect here
  '/ruffleopt': () => [
    '<div id="c"></div><script>window.RufflePlayer=window.RufflePlayer||{};window.RufflePlayer.config={polyfills:false};window.go=(id,o,own)=>{const p=RufflePlayer.newest().createPlayer();p.id=id;p.style.width="300px";p.style.height="100px";document.getElementById("c").appendChild(p);if(own)p.config=own;return p.ruffle().load({url:"/ruffleopt.swf",allowScriptAccess:true,autoplay:"on",...o})};' +
      'window.addEventListener("load",()=>{go("m",{allowFullScreen:true,forceScale:true,scale:"showAll",letterbox:"on",warnOnUnsupportedContent:false,publicPath:"/x/",parameters:{a:"1 & 2"}});go("n",{});' +
      'go("o",{url:"/old/ruffleopt.swf?x=1",urlRewriteRules:[["/ruffleopt.swf","/wrong"],[location.origin+"/old/ruffleopt.swf?x=1","/ruffleopt.swf"]],frameRate:50,playerVersion:9,maxExecutionDuration:{secs:40,nanos:0},contextMenu:"rightClickOnly",gamepadButtonMapping:{south:32},scrollingBehavior:"always",parameters:"show=1",fontSources:["/fonts/LiberationMono-Regular.ttf"],defaultFonts:{sans:["No Such Font","Liberation Mono"]}},{letterbox:"on"})})</script>',
  ],
  // the size after load(), as Newgrounds does it (a, b by a style sheet), no size (c), a width alone (d, e), and one long after the start (f)
  '/latesize': [
    '<style id="st"></style><script>window.RufflePlayer={config:{polyfills:false}};window.addEventListener("load",()=>{const go=(id,f)=>{const p=RufflePlayer.newest().createPlayer();p.id=id;document.body.appendChild(p);p.ruffle().load({url:"/ruffleopt.swf",autoplay:"on",allowScriptAccess:true,forceScale:true,scale:"showAll"});if(f)f(p)};' +
      'go("a",(p)=>{p.style.width="300px";p.style.height="200px"});go("b",()=>{document.getElementById("st").textContent="#b{width:260px;height:130px}"});go("c");go("d",(p)=>{p.style.width="240px"});go("e",(p)=>{p.setAttribute("width","180")});go("f",(p)=>setTimeout(()=>{p.style.width="220px";p.style.height="160px"},4000))})</script>',
  ],
  // Ruffle's splashScreen: seen holds what showed, frame by frame, before the movie. splash: the same, asking for the screen; splashcsp: where a policy forbids WebAssembly
  '/nosplash': [SPLASH(false)],
  '/splash': [SPLASH(true)],
  '/splashcsp': [SPLASH(false), { 'content-security-policy': "script-src 'unsafe-inline'" }],
  '/archive': [
    '<div id="c"></div><script>const F=window.fetch;window.fetch=async(r,o)=>{const u=typeof r==="string"?r:r.url||String(r);return/virtual\\.swf/.test(u)?F("/pageapi.swf"):F(r,o)};window.addEventListener("load",()=>{const p=window.RufflePlayer.newest().createPlayer();p.id="m";p.style.width="200px";p.style.height="100px";p.addEventListener("loadedmetadata",()=>{window.meta=p.ruffle().metadata});document.getElementById("c").appendChild(p);p.ruffle().load({url:"/virtual.swf"}).then(()=>{window.done=true})})</script>',
  ],
  '/forms': [
    '<script>window.RufflePlayer={config:{}}</script><embed src="/st3dtri60.swf" width="50" height="50"><ruffle-embed id="m" src="/pageapi.swf" width="200" height="100"></ruffle-embed><video width="100" height="50"><embed id="v" src="/pageapi.swf"></video><embed id="y" type="application/x-shockwave-flash" src="https://www.youtube.com/v/x" width="100" height="50">',
  ],
  '/cross': () => [
    `<embed id="m" src="http://127.0.0.1:${other}/pageapi.swf" width="200" height="100" allowscriptaccess="always">`,
  ],
  '/helper': [
    '<div style="position:absolute;left:-9999px;top:-9999px;width:1px;height:1px;overflow:hidden;opacity:0"><embed id="m" src="/pageapi.swf" width="1" height="1" allowscriptaccess="always"></div><embed id="n" src="/pageapi.swf" width="200" height="100">',
  ],
  '/late': [
    '<div id="c"></div><script>setTimeout(()=>{document.getElementById("c").innerHTML=\'<object id="m" type="application/x-shockwave-flash" data="/pageapi.swf" width="200" height="100"></object>\'},500)</script>',
  ],
};
const serve = () =>
  http.createServer((q, r) => {
    const u = q.url.split('?')[0],
      pg = typeof pages[u] === 'function' ? pages[u]() : pages[u];
    if (pg) {
      r.writeHead(200, { 'content-type': 'text/html', ...pg[1] });
      return r.end('<!doctype html><title>t</title><body>' + pg[0]);
    }
    const f = u.startsWith('/fonts/')
      ? path.join(FONTS, path.basename(u))
      : u.startsWith('/ruffle/') && RUF
        ? path.join(RUF, path.basename(u))
        : path.join(T, path.basename(u));
    if (!fs.existsSync(f)) {
      r.writeHead(404);
      return r.end();
    }
    r.writeHead(200, {
      'content-type': /\.swf$/.test(f)
        ? 'application/x-shockwave-flash'
        : /\.js$/.test(f)
          ? 'text/javascript'
          : /\.wasm$/.test(f)
            ? 'application/wasm'
            : 'text/plain',
    });
    fs.createReadStream(f).pipe(r);
  });
exports.start = async (ruffle) => {
  RUF = ruffle;
  const a = serve().listen(0),
    b = serve().listen(0);
  await new Promise((ok) => setTimeout(ok, 100));
  other = b.address().port;
  return {
    base: `http://localhost:${a.address().port}`,
    close: () => {
      a.close();
      b.close();
    },
  };
};

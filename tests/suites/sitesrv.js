// The site's layout (/reflashed.js, /js, /assets) served from the source tree, for settingstest.js and pagetest.js.
const path = require('path');
const R = path.join(__dirname, '../..'),
  W = process.env.AIRW || '/home/user/dl/air/w';
const map = (u) => {
  if (u === '/reflashed.js') return path.join(R, 'web/reflashed.js');
  if (u.startsWith('/js/air/')) return path.join(__dirname, u.slice(8));
  if (u.startsWith('/js/')) return path.join(R, 'web', u.slice(4));
  if (/^\/tests\/\w+\.swf$/.test(u)) return path.join(R, 'tools', u.slice(1));
  if (u === '/assets/air_player.wasm') return process.env.WASM || path.join(W, 'pl/air_player.wasm');
  if (u === '/assets/air_player_nt.wasm')
    return process.env.WASM_NT || path.join(W, 'v_nt/pl/air_player.opt.wasm');
  if (u === '/assets/ding.wav') return process.env.DING_WAV || path.join(W, 'win7/ding.wav');
  if (u === '/assets/settings.swf') return process.env.SETTINGS_SWF || path.join(W, 'fp35/settings.swf');
  if (u === '/assets/gles2_sigs.json') return path.join(R, 'web/gles2_sigs.json');
  if (u === '/assets/gl_extra.json') return path.join(R, 'reflashed/plat/gl_extra.json');
  if (u.startsWith('/assets/fonts/')) return path.join(__dirname, u.slice(8));
  return null;
};
const types = {
  '.html': 'text/html',
  '.js': 'text/javascript',
  '.wasm': 'application/wasm',
  '.json': 'application/json',
  '.css': 'text/css',
};
module.exports = { map, types };

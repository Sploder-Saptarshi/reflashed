// Draws the PNG icons from extension/icons/reflashed.svg:  NODE_PATH=$(npm root -g) node tools/icons.js
'use strict';
const fs = require('fs'), path = require('path'), { chromium } = require('playwright'), D = path.join(__dirname, '../extension/icons');
(async () => {
  const b = await chromium.launch(process.env.CHROME ? { executablePath: process.env.CHROME } : {}), p = await b.newPage(), svg = 'data:image/svg+xml;base64,' + fs.readFileSync(D + '/reflashed.svg').toString('base64');
  for (const n of [16, 32, 48, 128]) { await p.setViewportSize({ width: n, height: n }); await p.setContent(`<body style="margin:0"><img width=${n} height=${n} style="display:block" src="${svg}">`); await p.waitForFunction(() => document.images[0].complete); await p.screenshot({ path: `${D}/${n}.png` }); }
  await b.close();
})();

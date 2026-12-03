// Screenshots of the web file manager and web IDE (called by make_screenshots.py)
// usage: node web_shots.js PORT PIN DOCSDIR
const { chromium } = require('playwright');
const [port, pin, docs] = process.argv.slice(2);
const sleep = ms => new Promise(r => setTimeout(r, ms));
(async () => {
  const b = await chromium.launch();
  for (const scheme of ['light', 'dark']) {
    const sfx = scheme === 'light' ? '' : '-dark';
    const pg = await b.newPage({ viewport: { width: 1100, height: 720 }, deviceScaleFactor: 2, colorScheme: scheme });
    await pg.goto(`http://127.0.0.1:${port}/`);
    if (pin && pin !== '-') { await pg.fill('#pin', pin); await pg.keyboard.press('Enter'); }
    await pg.waitForSelector('#list');
    await sleep(600);
    await pg.screenshot({ path: `${docs}/web-files${sfx}.png` });
    console.log(`docs/web-files${sfx}.png`);
    await pg.evaluate("edit('/web.c')");
    await pg.waitForSelector('#ta', { state: 'visible' });
    await sleep(300);
    await pg.click('#brun');
    await pg.waitForSelector('#kin', { state: 'visible', timeout: 10000 });
    await sleep(1200);
    await pg.fill('#kin', 'PicoCalc');
    await pg.press('#kin', 'Enter');
    await sleep(2000);
    await pg.screenshot({ path: `${docs}/web-ide${sfx}.png` });
    console.log(`docs/web-ide${sfx}.png`);
    await pg.close();
  }
  await b.close();
})().catch(e => { console.error(e); process.exit(1); });

import fs from 'node:fs/promises';
import path from 'node:path';
import {pathToFileURL} from 'node:url';
const PC = process.env.HACHIMODOCK_PC;
if (!PC) throw new Error('Set HACHIMODOCK_PC to the pc/ directory of a HachimoDock source checkout');
const [origin, pkg, varsFile, out] = process.argv.slice(2);
const {chromium} = await import(pathToFileURL(PC + '/node_modules/playwright/index.mjs'));
const read = async n => JSON.parse(await fs.readFile(path.join(pkg, n), 'utf8'));
const runtime = await read('runtime/widget.json'), buttons = await read('buttons.json'), manifest = await read('component.json');
const vars = JSON.parse(await fs.readFile(varsFile, 'utf8'));
const browser = await chromium.launch({executablePath: '/usr/bin/google-chrome', headless: true});
try {
  const page = await browser.newPage({viewport: {width: 700, height: 520}, deviceScaleFactor: 1});
  page.on('pageerror', e => console.error('pageerror', e.message));
  await page.route('**/__cover', r => r.fulfill({contentType: 'text/html', body: '<html lang="zh"><head><link rel="stylesheet" href="/src/styles.css"></head><body style="margin:0"><main id="cover" style="width:640px;height:480px"></main></body></html>'}));
  await page.goto(origin + '/__cover');
  await page.evaluate(async ({runtime, buttons, manifest, vars}) => {
    const {default: refresh} = await import('/@react-refresh');
    refresh.injectIntoGlobalHook(window); window.$RefreshReg$ = () => {}; window.$RefreshSig$ = () => t => t;
    window.__vite_plugin_react_preamble_installed__ = true;
    const React = (await import('/node_modules/.vite/deps/react.js')).default;
    const dom = await import('/node_modules/.vite/deps/react-dom_client.js');
    const createRoot = dom.createRoot || dom.default.createRoot;
    const {AppSurface} = await import('/src/component-center/AppSurface.jsx');
    const {initialApp} = await import('/src/component-center/app-runtime.js');
    const base = initialApp(runtime);
    const snapshot = {...base, vars: {...base.vars, ...vars}, values: {}, ui: {mode: 0, actions: ['host.refresh', 'host.resume', 'host.cancel']}};
    const style = document.createElement('style'); style.textContent = '#cover > *{width:640px!important;height:480px!important;border-radius:0!important}'; document.head.append(style);
    createRoot(document.querySelector('#cover')).render(React.createElement(AppSurface, {componentId: manifest.id, runtime, snapshot, bindings: buttons, active: true}));
  }, {runtime, buttons, manifest, vars});
  await page.waitForTimeout(1200);
  await page.locator('#cover').screenshot({path: out});
} finally { await browser.close(); }

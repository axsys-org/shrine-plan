// Measure synchronous mount + bind of a retained input subtree in Chromium.
import {createRequire} from 'node:module';
import {resolve} from 'node:path';
import {fileURLToPath} from 'node:url';

const [mash, baseline] = process.argv.slice(2);
if (!mash) throw Error('Usage: node bench-action-bindings.mjs MASH_ROOT [BASELINE_ADAPTER.js]');
const {chromium} = createRequire(resolve(mash, 'tests/integration/package.json'))('@playwright/test');
const current = fileURLToPath(new URL('../goo-actions.js', import.meta.url));
const adapters = baseline ? [resolve(baseline), current] : [current];
const browser = await chromium.launch({headless: true});

try {
  for (const count of [32, 384]) {
    const pages = [];
    for (const path of adapters) {
      const page = await browser.newPage({
        viewport: {width: 390, height: 844}, isMobile: true, hasTouch: true, deviceScaleFactor: 3
      });
      await page.addScriptTag({path});
      await page.evaluate(count => {
        const controls = Array.from({length: count}, (_, i) => ({kind: 'input', id: 'i' + i, slot: '/f' + i}));
        const html = controls.map(({id}) => '<input data-node="' + id + '">').join('');
        const data = {controls, html, context: {width: 390, textScale: 1, direction: 'ltr'}};
        const container = document.body.appendChild(document.createElement('div'));
        window.measureBindings = () => {
          const start = performance.now();
          GooActions.mount(container, data, true, false);
          GooActions.bind(container, {controls});
          return performance.now() - start;
        };
      }, count);
      pages.push(page);
    }
    const samples = pages.map(() => []);
    for (let i = 0; i < 48; i++) {
      for (let j = 0; j < pages.length; j++) {
        const index = (i + j) % pages.length;
        const ms = await pages[index].evaluate(() => window.measureBindings());
        if (i >= 8) samples[index].push(ms);
      }
    }
    for (const [index, values] of samples.entries()) {
      values.sort((a, b) => a - b);
      console.log(JSON.stringify({
        adapter: adapters[index], controls: count, samples: values.length,
        medianMs: values[19], p95Ms: values[37]
      }));
    }
    await Promise.all(pages.map(page => page.close()));
  }
} finally {
  await browser.close();
}

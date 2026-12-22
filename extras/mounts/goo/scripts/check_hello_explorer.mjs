// Run only against a disposable Hello Grove world. Restore the note after the replay.
import assert from 'node:assert/strict';
import {isDeepStrictEqual} from 'node:util';
import {mkdir, writeFile} from 'node:fs/promises';
import {createRequire} from 'node:module';
import {resolve} from 'node:path';

const [base, mash, output] = process.argv.slice(2);
if (!base || !mash || !output) throw new Error('Usage: check_hello_explorer.mjs EDEN_URL MASH_ROOT OUTPUT_DIR');
const {chromium} = createRequire(resolve(mash, 'tests/integration/package.json'))('@playwright/test');
const subject = '/0x11/app/hello_grove/notes/first';
const original = 'Hello from Grove.';
const replacement = 'One note, two hosts.';
const browser = await chromium.launch({headless: true, executablePath: process.env.CHROMIUM_EXECUTABLE});
const page = await browser.newPage({viewport: {width: 640, height: 760}, deviceScaleFactor: 1});
page.setDefaultTimeout(60000);
await mkdir(output, {recursive: true});

const network = [];
const pending = [];
const errors = [];
const stages = {};
let phase = 'initial';
page.on('pageerror', error => errors.push(String(error)));
page.on('response', response => {
  const url = new URL(response.url());
  if (!['/goo/source', '/goo/render', '/goo/act'].includes(url.pathname)) return;
  const request = response.request();
  const record = {phase, path: url.pathname, query: Object.fromEntries(url.searchParams),
    form: Object.fromEntries(new URLSearchParams(request.postData())), status: response.status()};
  network.push(record);
  pending.push(response.json().then(body => { record.body = body; }, error => {record.error = String(error);}));
});
const rows = page.locator('.goo-topos-member');
const first = rows.locator('xpath=self::*[@subject="' + subject + '"]');
const reader = page.locator('.goo-follow');
const button = name => reader.getByRole('button', {name, exact: true});
const field = name => reader.getByRole('textbox', {name, exact: true});
const writes = () => network.filter(record => record.path === '/goo/act');

function* presentations(value) {
  if (!value || typeof value !== 'object') return;
  if (value.display?.nodes && value.controls && value.snapshot) yield value;
  for (const child of Object.values(value)) if (typeof child === 'object') yield* presentations(child);
}

async function snapshot(stage) {
  const mounted = await page.evaluate(() => [...document.querySelectorAll('[data-render-context]')]
    .filter(el => el.gooDisplay && el.checkVisibility())
    .map(el => {
      const inspect = window.GooInspection.capture(el);
      return {subject: inspect.subject, view: inspect.view, display: el.gooDisplay,
        selected: el.closest('.goo-topos-member')?.getAttribute('aria-selected') === 'true',
        values: Object.fromEntries([...el.querySelectorAll('[data-input-slot]')].map(input => [input.dataset.inputSlot, input.value]))};
    }));
  await Promise.all(pending);
  const seen = network.flatMap(record => [...presentations(record.body)]);
  const surfaces = mounted.map(surface => {
    const bundle = seen.findLast(data => data.view === surface.view &&
      (data.snapshot.subject || data.snapshot.target) === surface.subject && isDeepStrictEqual(data.display, surface.display));
    assert.ok(bundle, 'missing wire bundle for mounted display ' + surface.view);
    return {subject: surface.subject, view: surface.view, selected: surface.selected, context: bundle.context,
      snapshot: bundle.snapshot, display: surface.display,
      controls: bundle.controls, values: surface.values};
  });
  assert.ok(surfaces.length >= 2, 'expected two prepared list member presentations');
  if (stage !== 'initial') assert.ok(surfaces.some(s => s.subject === subject && s.selected));
  stages[stage] = {surfaces, writes: writes().length};
  await writeFile(resolve(output, 'explorer-wire.json'), JSON.stringify(network, null, 2));
  await page.screenshot({path: resolve(output, 'explorer-' + stage + '.png')});
}

try {
  await page.goto(new URL('/hello-grove', base).href);
  await page.waitForFunction(() => [...document.querySelectorAll('.goo-topos-member')].filter(
    row => row.gooDisplay || [...row.querySelectorAll('[data-render-context]')].some(el => el.gooDisplay)).length >= 2);
  await snapshot('initial');
  phase = 'selected';
  await first.press('Enter');
  await reader.getByText(original, {exact: true}).waitFor();
  await snapshot('selected');
  phase = 'editing';
  await button('Edit').click();
  assert.equal(await field('Lede').inputValue(), 'First note');
  assert.equal(await field('Content').inputValue(), original);
  await snapshot('editing');
  await field('Content').fill(replacement);
  assert.equal(writes().length, 0, 'selection, navigation and draft edits must not write');
  phase = 'saved';
  await button('Save and read').click();
  await reader.getByText(replacement, {exact: true}).waitFor();
  await page.getByText('Saved.', {exact: true}).waitFor();
  await snapshot('saved');
  assert.equal(writes().length, 1);
  const [save] = writes();
  assert.equal(save.status, 200);
  assert.equal(save.form.target, subject);
  assert.equal(save.form['input:/sys/content'], replacement);
  assert.equal(save.form['input:/sys/lede'], 'First note');
  const editor = stages.editing.surfaces.find(s => s.view === save.form.view && s.subject === subject);
  for (const key of ['expected', 'displayed', 'publication']) assert.equal(save.form[key], editor.snapshot[key]);
  phase = 'reloaded';
  await page.reload();
  await first.press('Enter');
  await reader.getByText(replacement, {exact: true}).waitFor();
  await snapshot('reloaded');
  const detail = stages.reloaded.surfaces.find(s => s.subject === subject && !s.selected);
  assert.equal(detail.snapshot.expected, save.body.expected);
  assert.ok(detail.snapshot.coveredOperationIds.includes(save.form.invocation));
  assert.deepEqual(errors, []);
  await writeFile(resolve(output, 'explorer.json'), JSON.stringify({engine: browser.version(), subject,
    original, replacement, stages, save}, null, 2));
  phase = 'restore';
  await button('Edit').click();
  await field('Content').fill(original);
  await button('Save and read').click();
  await reader.getByText(original, {exact: true}).waitFor();
  console.log('Explorer selected, edited, saved, reloaded and restored the note.');
} finally {
  await browser.close();
}

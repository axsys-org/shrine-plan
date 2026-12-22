// Exercise the published Foil fixture with the normal Explorer DOM bindings.
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {createRequire} from 'node:module';
import {resolve} from 'node:path';
const [fixturePath, mash] = process.argv.slice(2);
if (!fixturePath || !mash) throw Error('Usage: check_slider_browser.mjs FIXTURE_JSON MASH_ROOT');
const fixture = JSON.parse(await readFile(fixturePath,'utf8'));
const {chromium} = createRequire(resolve(mash,'tests/integration/package.json'))('@playwright/test');
const browser = await chromium.launch({headless:true, executablePath:process.env.CHROMIUM_EXECUTABLE});
async function mount(page, prepared = fixture) {
  await page.setContent('<meta name="viewport" content="width=device-width,initial-scale=1"><main></main>');
  await page.addScriptTag({path:new URL('../../explorer/goo-actions.js',import.meta.url).pathname});
  await page.evaluate(fixture => {
    const target = document.querySelector('main');
    const controls = fixture.controls ?? ['radius','option','live'].map(id=>({kind:'input',id,slot:'/'+id}));
    const data = {...fixture,controls,context:fixture.display.context};
    window.mount = preserve => {
      GooActions.mount(target,data,preserve,false);
      GooActions.bind(target,{controls:data.controls});
    };
    window.mount(false);
  },prepared);
}
try {
  const page = await browser.newPage();
  await mount(page);
  if (fixture.mixed) {
    const groups = await browser.newPage();
    await mount(groups, fixture.mixed);
    const parent = groups.getByRole('checkbox',{name:'All files',exact:true});
    const locked = groups.getByRole('checkbox',{name:'Locked',exact:true});
    assert.equal(await parent.evaluate(el => el.indeterminate), true);
    assert.equal(await locked.isChecked(), true);
    assert.equal(await locked.isDisabled(), true);
    await locked.evaluate(el => el.click());
    assert.equal(await groups.locator('[data-input-slot="/locked"]').inputValue(), 'true');
    await parent.click();
    assert.equal(await groups.locator('[data-input-slot="/all-files"]').inputValue(), 'true');
    await groups.close();
  }
  const range = page.getByRole('slider',{name:'Corner radius',exact:true});
  const progress = page.getByRole('progressbar',{name:'Plates inked',exact:true});
  assert.equal(Number(await progress.getAttribute('aria-valuemin')),0);
  assert.equal(Number(await progress.getAttribute('aria-valuemax')),4);
  assert.equal(Number(await progress.getAttribute('aria-valuenow')),1);
  const inherit = page.getByRole('checkbox',{name:'Use default for Corner radius',exact:true});
  const bound = page.locator('[data-input-slot="/radius"]');
  assert.equal(await inherit.isChecked(),true);
  assert.equal(await bound.inputValue(),'');
  await range.press('Home');
  assert.equal(await bound.inputValue(),'0');
  assert.equal(await inherit.isChecked(),false);
  await range.press('End');
  await range.press('ArrowLeft');
  assert.equal(await bound.inputValue(),'11');
  await page.evaluate(() => window.mount(true));
  assert.equal(await range.inputValue(),'11');
  assert.equal(await range.evaluate(el=>el===document.activeElement),true);
  await inherit.check();
  assert.equal(await bound.inputValue(),'');
  assert.equal(await range.getAttribute('aria-valuetext'),'Default');
  await inherit.uncheck();
  assert.equal(await bound.inputValue(),'0');
  await range.press('ArrowRight');
  assert.equal(await bound.inputValue(),'1');
  const box = page.getByRole('checkbox',{name:'Snap to grid',exact:true});
  const sw = page.getByRole('switch',{name:'Live preview',exact:true});
  assert.equal(await box.isChecked(),false);
  assert.equal(await sw.isChecked(),true);
  const option = page.locator('[data-input-slot="/option"]');
  await option.evaluate(input => {
    input.value = 'mixed';
    input.dispatchEvent(new Event('input', {bubbles:true}));
    input.dataset.edits = '0';
    input.addEventListener('input', () => input.dataset.edits = String(Number(input.dataset.edits) + 1));
  });
  assert.equal(await box.evaluate(el => el.indeterminate), true);
  await box.press('Space');
  assert.equal(await box.evaluate(el => el.indeterminate), false);
  assert.equal(await option.getAttribute('data-edits'), '1');
  await sw.click();
  assert.equal(await page.locator('[data-input-slot="/option"]').inputValue(),'true');
  assert.equal(await page.locator('[data-input-slot="/live"]').inputValue(),'false');
  await page.evaluate(()=>window.mount(true));
  assert.equal(await box.isChecked(),true);
  assert.equal(await sw.isChecked(),false);
  assert.equal(await sw.evaluate(el=>el===document.activeElement),true);
  await sw.press('Space');
  assert.equal(await page.locator('[data-input-slot="/live"]').inputValue(),'true');
  await page.evaluate(() => {
    const hidden = document.querySelector('[data-input-slot="/option"]');
    hidden.disabled = true;
    GooActions.bind(document.querySelector('main'),{controls:[{kind:'input',id:'option',slot:'/option'}]});
  });
  assert.equal(await box.isDisabled(),true);
  const label = await box.locator('..').boundingBox();
  await page.mouse.click(label.x + label.width / 2, label.y + label.height / 2);
  assert.equal(await page.locator('[data-input-slot="/option"]').inputValue(),'true');
  const mobile = await browser.newPage({isMobile:true, hasTouch:true, deviceScaleFactor:2,
    viewport:{width:390,height:844}});
  await mount(mobile);
  const touchBox = mobile.getByRole('checkbox',{name:'Snap to grid',exact:true});
  const touchSwitch = mobile.getByRole('switch',{name:'Live preview',exact:true});
  await touchBox.tap();
  await touchSwitch.tap();
  await mobile.setViewportSize({width:844,height:390});
  await mobile.evaluate(()=>window.mount(true));
  assert.equal(await touchBox.isChecked(),true);
  assert.equal(await touchSwitch.isChecked(),false);
  assert.equal(await mobile.locator('[data-input-slot="/option"]').inputValue(),'true');
  assert.equal(await mobile.locator('[data-input-slot="/live"]').inputValue(),'false');
  await touchSwitch.tap();
  assert.equal(await mobile.locator('[data-input-slot="/live"]').inputValue(),'true');
  console.log('Explorer controls passed semantics, keyboard, pointer, retained focus, and touch across viewport rotation.');
} finally {
  await browser.close();
}

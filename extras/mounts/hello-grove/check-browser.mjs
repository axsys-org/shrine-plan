// Run against a disposable tutorial instance. Save and restore the first note.
import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {resolve} from 'node:path';
import {mkdir,writeFile} from 'node:fs/promises';
const [base,mash,out='/tmp/hello-grove-browser']=process.argv.slice(2);
if(!base||!mash)throw Error('Usage: check-browser.mjs URL MASH_ROOT [OUTPUT]');
const engines=createRequire(resolve(mash,'tests/integration/package.json'))('@playwright/test');
await mkdir(out,{recursive:true});const results=[];
async function mobileComposition(browser) {
  const context = await browser.newContext({
    viewport: {width: 390, height: 844}, deviceScaleFactor: 3, isMobile: true, hasTouch: true
  });
  const page = await context.newPage();
  page.setDefaultTimeout(30000);
  try {
    const writes = [];
    page.on('request', request => {
      if (new URL(request.url()).pathname === '/goo/act') writes.push(new URLSearchParams(request.postData()));
    });
    await page.goto(base + '/hello-grove');
    await page.locator('.goo-topos-member[subject="/0x11/app/hello_grove/notes/first"]').tap();
    const reader = page.locator('.goo-follow');
    await reader.getByRole('button', {name: 'Edit', exact: true}).tap();
    await reader.getByRole('textbox', {name: 'Lede', exact: true}).waitFor();
    const input = reader.getByRole('textbox', {name: 'Content', exact: true});
    const save = reader.getByRole('button', {name: 'Save and read', exact: true});
    await input.tap();
    await input.fill('');
    const ime = await context.newCDPSession(page);
    await ime.send('Input.imeSetComposition', {text: 'ש', selectionStart: 1, selectionEnd: 1});
    const composingInput = await input.elementHandle();
    try {
      await page.setViewportSize({width: 844, height: 390});
      await page.evaluate(() => new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve))));
      assert.deepEqual(await composingInput.evaluate(el => [el.isConnected, document.activeElement === el, el.gooComposing, el.value]), [true, true, true, 'ש']);
      assert.equal(await input.evaluate(el => document.activeElement === el), true);
      assert.equal(await save.isVisible(), true);
    } finally {
      await composingInput.dispose();
    }
    await ime.send('Input.insertText', {text: 'שם'});
    assert.equal(await input.evaluate(el => el.gooComposing), false);
    assert.equal(await input.inputValue(), 'שם');
    await save.tap();
    await reader.getByText('שם', {exact: true}).waitFor();
    await page.setViewportSize({width: 390, height: 844});
    assert.equal(writes.length, 1);
    await reader.getByRole('button', {name: 'Edit', exact: true}).tap();
    await input.tap();
    await input.fill('');
    await ime.send('Input.imeSetComposition', {text: 'とうきょう', selectionStart: 5, selectionEnd: 5});
    assert.equal(await input.evaluate(el => el.gooComposing), true);
    // Activate while the field still has focus. A pointer focus change can
    // commit the IME before click, masking premature capture by other clients.
    await save.evaluate(button => button.click());
    await page.getByText('Finish composing text before applying this action.', {exact: true}).first().waitFor();
    assert.equal(writes.length, 1);
    await ime.send('Input.insertText', {text: '東京'});
    assert.equal(await input.inputValue(), '東京');
    assert.equal(await input.evaluate(el => el.gooComposing), false);
    const admitted = page.waitForResponse(r => new URL(r.url()).pathname === '/goo/act');
    await save.tap();
    assert.equal((await admitted).status(), 200);
    assert.equal(writes.length, 2);
    assert.equal(writes[1].get('input:/sys/content'), '東京');

    // The prepared font profile covers ASCII and unpointed Hebrew. Its
    // Values editor can still read and repair the exact committed Japanese.
    const popup = context.waitForEvent('page');
    await reader.getByRole('link', {name: 'Open record values'}).tap();
    const values = await popup;
    const field = values.locator('details[data-value-slot="/sys/content"]');
    await field.locator('summary').tap();
    const body = field.locator('textarea[data-value-input="value"]');
    assert.equal(await body.inputValue(), '東京');
    await body.fill('Hello from Grove.');
    const repaired = values.waitForResponse(r => new URL(r.url()).pathname === '/goo/edit-value');
    await field.getByRole('button', {name: 'Save', exact: true}).tap();
    assert.equal((await repaired).status(), 200);
    await values.close();
    await page.reload();
    await page.locator('.goo-topos-member[subject="/0x11/app/hello_grove/notes/first"]').tap();
    await reader.getByText('Hello from Grove.', {exact: true}).waitFor();
  } catch (error) {
    console.error(await page.locator('body').innerText());
    throw error;
  } finally {
    await context.close();
  }
}
for(const name of (process.env.BROWSERS||'chromium,firefox,webkit').split(',')) {
 const browser=await engines[name].launch({headless:true});
 const page=await browser.newPage({viewport:{width:1350,height:900}});
 page.setDefaultTimeout(30000);
 const errors=[],actions=[];page.on('pageerror',e=>errors.push(e.message));
 page.on('request',r=>{if(new URL(r.url()).pathname==='/goo/act')actions.push(r);});
 const first=page.locator('.goo-topos-member[subject="/0x11/app/hello_grove/notes/first"]');
 const reader=page.locator('.goo-follow');
 const text='Edited in '+name+' and retained after browser reload.';
 try {
  const response=await page.goto(base+'/hello-grove');assert.equal(response.status(),200);
  await first.waitFor();await first.press('Enter');
  await reader.getByText('Hello from Grove.',{exact:true}).waitFor();
  await reader.getByRole('button',{name:'Edit',exact:true}).click();
  const input=reader.locator('input[data-input-slot="/sys/content"]');
  await input.waitFor();assert.equal(await input.inputValue(),'Hello from Grove.');
  assert.equal(actions.length,0,'selection and recipe changes do not write records');
  await input.fill(text);
  await reader.getByRole('button',{name:'Save and read',exact:true}).click();
  await reader.getByText(text,{exact:true}).waitFor();assert.equal(actions.length,1);
  await page.reload();await first.waitFor();await first.press('Enter');
  await reader.getByText(text,{exact:true}).waitFor();
  await reader.getByRole('button',{name:'Edit',exact:true}).click();
  await input.fill('Hello from Grove.');
  await reader.getByRole('button',{name:'Save and read',exact:true}).click();
  await reader.getByText('Hello from Grove.',{exact:true}).waitFor();
  await page.setViewportSize({width:680,height:900});
  assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1));
  assert.deepEqual(errors,[]);
  await page.screenshot({path:resolve(out,name+'.png'),fullPage:true});
  if (name === 'chromium') await mobileComposition(browser);
  results.push({engine:name,version:browser.version(),passed:true,checks:['keyboard selection','read/edit/save','no write on selection or Edit','reload restoration','restore original text','narrow layout','no uncaught errors',...(name === 'chromium' ? ['touch activation','rotate during active Hebrew composition','visible committed Hebrew','uncommitted Japanese blocks Save','exact Japanese receipt and Values recovery'] : [])]});
  console.log(name,'passed');
 } catch(error) {
  await page.screenshot({path:resolve(out,name+'-failure.png'),fullPage:true});
  console.error(await page.locator('body').innerText());
  results.push({engine:name,version:browser.version(),passed:false,error:String(error),errors});throw error;
 } finally {await writeFile(resolve(out,'results.json'),JSON.stringify(results,null,2)+'\n');await browser.close();}
}

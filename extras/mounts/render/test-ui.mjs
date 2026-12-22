// Run from the native build directory. Use the same pipe as a local terminal.
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { once } from "node:events";
import { createRequire } from "node:module";
import { setTimeout as delay } from "node:timers/promises";

const { chromium } = createRequire(import.meta.url)(process.env.PLAYWRIGHT_PACKAGE || "playwright");
const app = spawn("./grove-scene", [...process.argv.slice(2), "--ui"]);
const exit = once(app, "exit");
let log = "", browser;
for (const stream of [app.stdout, app.stderr]) stream.on("data", chunk => { log += chunk; });
async function expect(pattern) {
  for (let i = 0; i < 600 && app.exitCode === null; ++i) {
    const match = log.match(pattern);
    if (match) return match[0];
    await delay(50);
  }
  throw Error("Missing " + pattern + "\n" + log.slice(-1500).replace(/http:\/\/127\.0\.0\.1:\d+\/\w+\//g, "[local session]"));
}
try {
  const url = await expect(/http:\/\/127\.0\.0\.1:\d+\/[a-f0-9]{40}\//);
  const {origin} = new URL(url);
  assert.equal((await fetch(origin + "/stream")).status, 404);
  browser = await chromium.launch({executablePath: process.env.CHROMIUM});
  const page = await browser.newPage();
  const response = await page.goto(url);
  assert.equal(response.status(), 200);
  assert.equal(response.headers()["referrer-policy"], "no-referrer");
  const slider = page.getByRole("slider", {name: "Roughness"});
  const controls = page.getByRole("slider");
  // The HTTP response contains the shell. The first event supplies the controls.
  await check(0, 320, "Original");
  assert.deepEqual(await controls.evaluateAll(es => es.map(e => [e.id, e.max])), [
    ["roughness", "1000"], ["metallic", "1000"], ["azimuth", "6283"], ["exposure", "4000"]
  ]);
  async function check(revision, value, author) {
    await page.getByText("Rev " + revision, {exact: true}).waitFor();
    assert.equal(await slider.inputValue(), String(value));
    assert.equal(await page.locator("footer span").last().textContent(), author);
    await expect(new RegExp("Grove revision " + revision + " +both mounts \\["
        + value + " 1000 0 1000\\] +GPU " + (revision ? 4 : 16) + " bytes"));
  }
  const observer = await browser.newPage();
  let streams = 0;
  observer.on("request", req => { if (req.url() === url + "stream") ++streams; });
  await observer.goto(url);
  await observer.getByText("Rev 0", {exact: true}).waitFor();
  await page.getByText("Matte", {exact: true}).click();
  await check(1, 875, "Shrine UI");
  app.stdin.write("(bunny/read eden)\n");
  await expect(/revision = 1\s+projection = "875"/);
  const set = async (revision, value, source = origin, field = "roughness") =>
    (await fetch(url + "set", {method: "POST", headers: {Origin: source},
      body: new URLSearchParams({revision, field, value})})).status;
  assert.equal(await set(0, 875), 200);
  assert.equal(await set(0, 111), 409);
  assert.equal(await set(1, 1001), 422);
  assert.equal(await set(1, 100, "https://other.invalid"), 403);
  assert.equal(await set(1, "(bunny/read eden)"), 400);
  assert.equal(await set(1, 0, origin, "expected"), 422);
  assert.equal(await set(1, 0, origin, "unknown"), 422);
  assert.equal(await set(1, 6284, origin, "azimuth"), 422);
  assert.equal(await set(1, 4, origin, "/finish/roughness"), 422);
  app.stdin.write(`(bunny/preset eden (bunny/read eden) '/finish/roughness "Gloss")\n`);
  await check(2, 110, "Eden");
  await observer.getByText("Rev 2", {exact: true}).waitFor();
  assert.equal(await observer.getByRole("slider", {name: "Roughness"}).inputValue(), "110");
  await slider.press("ArrowRight");
  await check(3, 111, "Shrine UI");
  const {x, y, width, height} = await slider.boundingBox();
  await page.mouse.move(x + width / 2, y + height / 2);
  await page.mouse.down();
  await page.mouse.move(x + width - 2, y + height / 2, {steps: 24});
  await page.mouse.up();
  await page.waitForFunction(() => document.querySelector("#roughness").getAttribute("aria-valuetext") === "1.000");
  const revision = Number((await page.locator("footer code").innerText()).split(" ")[1]);
  assert.ok(revision > 4);
  await observer.getByText("Rev " + revision, {exact: true}).waitFor();
  assert.equal(await observer.getByRole("slider", {name: "Roughness"}).inputValue(), "1000");
  await page.reload();
  await check(revision, 1000, "Shrine UI");
  app.stdin.write("(bunny/read eden)\n");
  await expect(/projection = "1000"/);
  // Two tabs with the same base revision. Exactly one can advance it.
  const race = await Promise.all([set(revision, 222), set(revision, 444)]);
  assert.deepEqual([...race].sort(), [200, 409]);
  let latest = revision + 1;
  await check(latest, race[0] === 200 ? 222 : 444, "Shrine UI");
  const base = race[0] === 200 ? 222 : 444;
  const values = [base, 1000, 0, 1000];
  for (const [i, key, value] of [[1, "Home", 0], [2, "End", 6283], [3, "End", 4000],
                                 [3, "Home", 0], [2, "Home", 0], [1, "End", 1000]]) {
    await controls.nth(i).press(key);
    values[i] = value;
    await observer.getByText("Rev " + (++latest), {exact: true}).waitFor();
    assert.deepEqual(await observer.getByRole("slider").evaluateAll(es => es.map(e => +e.value)), values);
    assert.equal(await controls.nth(i).getAttribute("aria-valuetext"), (value/1000).toFixed(3));
    await expect(new RegExp("Grove revision " + latest + " +both mounts \\[" + values.join(" ") + "\\] +GPU 4 bytes"));
  }
  // Restore from Eden. Only exposure changes. Replay an old patch after
  // additional members have changed and check that the old receipt wins.
  assert.equal(await set(revision, base), 200);
  app.stdin.write('(shared/edit eden (bunny/read eden) "exposure" 1000).status\n');
  await check(++latest, base, "Eden");
  // Cross the HTTP foot's 512 pending-line limit with an active reader.
  // An automatic EventSource reconnect must not hide lost acknowledgements.
  if (process.env.SHRINE_UI_SOAK === "1") {
    for (let i = 0; i < 540; ++i) {
      const value = 100 + i;
      assert.equal(await set(latest, value), 200);
      await check(++latest, value, "Shrine UI");
    }
    app.stdin.write("(bunny/coat eden 875)\n");
    await check(++latest, 875, "Eden");
  }
  await observer.getByText("Rev " + latest, {exact: true}).waitFor();
  assert.equal(await observer.getByRole("slider", {name: "Roughness"}).inputValue(), await slider.inputValue());
  assert.equal(streams, 1);
  const writes = [...log.matchAll(/Grove revision (\d+) +both mounts .*?GPU (\d+) bytes/g)];
  // Only the unpaced pointer burst can commit more than once per draw.
  // Every discrete edit and the final scrub position must reach both views.
  assert.equal(+writes[0][1], 0);
  assert.equal(+writes.at(-1)[1], latest);
  for (let i = 1; i < writes.length; ++i) {
    const prior = +writes[i - 1][1], next = +writes[i][1];
    assert.ok(next > prior);
    if (next !== prior + 1) assert.ok(prior >= 3 && next <= revision);
    assert.equal(+writes[i][2], 4);
  }
  console.log("PASS", latest, "revisions,", writes.length - 1, "four-byte copies,",
    latest + 1 - writes.length, "pointer updates coalesced");
} finally {
  await browser?.close();
  app.kill();
  const timer = setTimeout(() => app.kill("SIGKILL"), 5000);
  await exit;
  clearTimeout(timer);
}

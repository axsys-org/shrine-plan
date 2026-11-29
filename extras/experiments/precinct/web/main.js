// Precinct: the harness as a base. This file joins the world, the map and the console.
import { createScene } from './scene.js';
import { createHud } from './hud.js';
import * as world from './world.js';
import { C, STATUS, shown } from './palette.js';

const $ = (s) => document.querySelector(s);
const state = { entities: [], taskId: null };
let model, scene, hud, weft = null, epoch = 0, busy = false, replay = null, frames = 0;

boot();

async function boot() {
  hud = createHud({
    layer: setLayer, weft: openWeft, replay: toggleReplay, task: pickTask,
    unit: (id) => select([scene.units.get(id)]), minimap: (x, z) => scene.flyTo(x, z),
  });
  model = await world.load(); epoch = model.epoch;
  hud.boot(model.live ? 'Raising the precinct' : 'World offline: raising the snapshot');
  scene = createScene($('#map'), $('#tags'), {
    select: (list, add) => select(add ? [...state.entities, ...list] : list),
    hover: (e, x, y) => hud.tip(e, x, y), command, focus, box: hud.box,
    frame: (t, dt) => {
      hud.drawPortrait(t); if (frames++ % 5 === 0) hud.drawMini(scene, model, state.entities);
      if (replay && (replay.wait -= dt) <= 0) { replay.wait = 0.5; stepReplay(); }     // paced by the scene clock, so a slow tab stays in step
    },
  });
  scene.sync(model); hud.setModel(model); refresh();
  setTimeout(() => hud.boot(null), 700);
  hud.say('precinct', model.live ? `linked to the world at epoch ${epoch}` : 'world offline, showing the bundled snapshot', model.live ? C.jade : C.amber);
  import('./weft.js').then((m) => {
    weft = m.createWeft($('#weft'), { onSelect: (id) => visit(id, false), onFocus: (id) => { weft.close(); visit(id, true); } });
  }).catch(() => hud.say('precinct', 'the weft overlay is not built yet', C.amber));
  window.addEventListener('keydown', onKey);
  if (model.live) setInterval(poll, 2500);
  window.__precinct = { get model() { return model; }, scene, hud, state, world };
}

// ------------------------------------------------------------------ selection
function select(list) {
  list = [...new Set(list.filter(Boolean))];
  const hands = list.filter((e) => e.type === 'unit');
  const next = hands.length ? hands.slice(0, 14) : list.slice(-1);
  if (next[0] !== state.entities[0]) state.taskId = null;
  state.entities = next; scene.setSelection(next);
  scene.setArcs(next[0]?.type === 'building' ? threads(next[0]) : []);
  refresh();
}
function refresh() { hud.setSelection(state, model); hud.setCard(cardFor()); }
function pickTask(id) { state.taskId = id === state.taskId ? null : id; refresh(); }
function focus(e) {
  if (e.type === 'building' && (e.layer === 'sealed') !== (scene.layer === 'under')) setLayer(e.layer === 'sealed' ? 'under' : 'surface');
  scene.flyTo(e.type === 'unit' ? e.pos.x : e.x, e.type === 'unit' ? e.pos.z : e.z, e.id === 'harness' ? 84 : 62);
}
function visit(taskId, fly) {
  const task = model.tasks.find((t) => t.id === taskId), b = task && scene.buildings.get(task.project); if (!b) return;
  if (fly) focus(b); select([b]); state.taskId = taskId; refresh();
}
function setLayer(next) {
  if (scene.layer === next) return;
  scene.setLayer(next); hud.layer(next);
  hud.alert(next === 'under' ? 'Undercroft · sealed to this node' : 'Surface · open to teammates', next === 'under' ? C.violet : C.cyan);
  scene.setArcs(state.entities[0]?.type === 'building' ? threads(state.entities[0]) : []); refresh();
}
// Cross-project prerequisites of a building, as arcs: jade into it, cyan out of it.
function threads(b) {
  const byId = new Map(model.tasks.map((t) => [t.id, t])), out = [], seen = new Set();
  for (const t of model.tasks) for (const d of t.after) {
    const dep = byId.get(d); if (!dep || dep.project === t.project || (t.project !== b.id && dep.project !== b.id)) continue;
    const key = dep.project + '>' + t.project; if (!seen.has(key)) { seen.add(key); out.push({ from: dep.project, to: t.project, color: t.project === b.id ? C.jade : C.cyan }); }
  }
  return out;
}

// ------------------------------------------------------------------ command card
function cardFor() {
  const e = state.entities[0], under = scene.layer === 'under';
  const tail = [
    { key: 'U', glyph: under ? '▲' : '▼', label: under ? 'Surface' : 'Undercroft', run: () => setLayer(under ? 'surface' : 'under') },
    { key: 'T', glyph: '⌗', label: 'Weft', run: () => openWeft() },
    { key: 'R', glyph: replay ? '■' : '↻', label: replay ? 'Stop' : 'Replay', run: toggleReplay },
    { key: 'H', glyph: '⛩', label: 'Sanctum', run: () => focus(scene.buildings.get('harness')) },
  ];
  if (!e) return [null, null, null, null, null, null, null, null, ...tail];
  if (e.type === 'unit') {
    const hands = state.entities;
    return [
      { key: 'Z', glyph: '■', label: 'Hold', title: 'Hold position here', run: () => hands.forEach((u) => scene.order(u, u.pos)) },
      { key: 'B', glyph: '⌂', label: 'Station', title: 'Return to station', run: () => hands.forEach((u) => scene.order(u, null)) },
      { key: 'F', glyph: '◎', label: 'Find', run: () => focus(hands[0]) },
      { key: 'V', glyph: '☾', label: 'Stand down', title: 'Mark dormant in the world', disabled: !hands.some((u) => u.data.status === 'working'), run: () => standDown(hands) },
      null, null, null, null, ...tail];
  }
  if (e.type === 'building') {
    const task = model.tasks.find((t) => t.id === state.taskId);
    return [
      { key: 'N', glyph: '＋', label: 'New task', run: () => newTask(e) },
      { key: 'G', glyph: '▶', label: 'Start', disabled: !task || task.status === 'active' || task.status === 'done', run: () => setStatus(task, 'active') },
      { key: 'C', glyph: '◆', label: 'Complete', disabled: !task || task.status === 'done', run: () => setStatus(task, 'done') },
      { key: 'O', glyph: '◇', label: 'Reopen', disabled: !task || task.status === 'open', run: () => setStatus(task, 'open') },
      { key: 'I', glyph: '⇢', label: 'Assign', title: 'Hand this task to a hand', disabled: !task || task.status === 'done', run: () => assign(task) },
      { key: 'F', glyph: '◎', label: 'Focus', run: () => focus(e) },
      { key: 'L', glyph: '⌒', label: 'In weft', disabled: !e.tasks.length, run: () => openWeft(state.taskId || e.tasks[0].id) },
      { key: 'X', glyph: '⌫', label: 'Clear', disabled: !task, run: () => pickTask(state.taskId) },
      ...tail];
  }
  return [{ key: 'F', glyph: '◎', label: 'Focus', run: () => focus(e) }, null, null, null, null, null, null, null, ...tail];
}

// ------------------------------------------------------------------ orders: each one is a write to the world
async function commit(records, local, say) {
  if (!model.live) { local(); world.finish(model); scene.sync(model); hud.setModel(model); refresh(); hud.say('snapshot', say + ' (not saved: world offline)', C.amber); return; }
  try { await world.write(records); hud.say('commander', say, C.white); await poll(); }
  catch (error) { hud.alert('Refused: ' + String(error.message || error).slice(0, 48), C.verm); }
}
function newTask(b) {
  hud.ask(`New task at ${b.data.title}`, 'Enter writes one record to the world. Esc cancels.', (title) => {
    refresh(); if (!title) return;
    let id = world.slug(title); while (model.tasks.some((t) => t.id === id)) id += '_2';
    const slots = { title, project: b.id, status: 'open', when: world.today(), source: 'commander' };
    state.taskId = id;
    commit([{ path: `${world.BASE}/${b.layer}/tasks/${id}`, slots }], () => model.tasks.push({ id, layer: b.layer, path: `${world.BASE}/${b.layer}/tasks/${id}`, by: '', after: [], summary: '', ...slots }), `queued “${title}”`);
  });
}
function setStatus(task, status) {
  const slots = status === 'open' ? { status } : { status, when: world.today() }, records = [{ path: task.path, action: 'poke', slots }];
  const holders = status === 'done' ? model.agents.filter((a) => a.task === task.id && a.status === 'working') : [];
  for (const a of holders) records.push({ path: a.path, action: 'poke', slots: { status: 'dormant' } });
  commit(records, () => { Object.assign(task, slots); holders.forEach((a) => { a.status = 'dormant'; }); }, `${STATUS[status].label.toLowerCase()}: ${task.title}`);
  if (status === 'done') { scene.pulse(task.project, C.jade, 1.4); hud.alert('Task complete · ' + task.title, C.jade); }
}
function assign(task) {
  hud.pick('Assign a hand', model.agents.map((a) => ({ label: a.title, sub: a.status, color: scene.units.get(a.id)?.color || C.dim, agent: a })), (choice) => {
    refresh(); if (!choice) return; const a = choice.agent, when = world.today();
    commit([{ path: task.path, action: 'poke', slots: { by: a.id, status: 'active', when } }, { path: a.path, action: 'poke', slots: { task: task.id, status: 'working', last: when } }],
      () => { Object.assign(task, { by: a.id, status: 'active', when }); Object.assign(a, { task: task.id, status: 'working' }); }, `${a.title} ordered to ${task.title}`);
    hud.alert('Order written to /agent/' + a.id, C.amber);
  });
}
function standDown(hands) {
  const working = hands.filter((u) => u.data.status === 'working');
  commit(working.map((u) => ({ path: u.data.path, action: 'poke', slots: { status: 'dormant' } })), () => working.forEach((u) => { u.data.status = 'dormant'; }), `${working.map((u) => u.data.title).join(', ')} stood down`);
}
// Right-click: hands move to a point, or take a building as their station.
function command(target, point) {
  const hands = state.entities.filter((e) => e.type === 'unit');
  if (!hands.length) { if (target) select([target]); return; }
  if (target?.type === 'building') {
    hands.forEach((u) => scene.order(u, null)); scene.pulse(target.id, C.amber);
    commit(hands.map((u) => ({ path: u.data.path, action: 'poke', slots: { station: target.id } })), () => hands.forEach((u) => { u.data.station = target.id; }), `${hands.map((u) => u.data.title).join(', ')} stationed at ${target.data.title}`);
  } else if (point) hands.forEach((u, i) => scene.order(u, { x: point.x + (i % 4) * 2.4 - 3.6, z: point.z + Math.floor(i / 4) * 2.4 }));
}

// ------------------------------------------------------------------ the live world
async function poll() {
  if (busy || !model.live) return; busy = true;
  try {
    const events = await world.since(epoch);
    $('#link').classList.remove('off');
    if (events.length) {
      for (const ev of events) { epoch = Math.max(epoch, ev.epoch); announce(ev); }
      const next = await world.load();
      if (next.live) { model = next; model.epoch = epoch; scene.sync(model); hud.setModel(model); if (!model.tasks.some((t) => t.id === state.taskId)) state.taskId = null; if (!hud.modal) refresh(); weft?.update(model); }
    }
  } catch { $('#link').classList.add('off'); $('#link').textContent = 'LINK LOST · retrying'; }
  finally { busy = false; }
}
function announce(ev) {
  const paths = (ev.touched || []).filter((p) => p.startsWith(world.BASE) || (p.startsWith(world.NODE + '/agent/') && !p.includes('/journal')));
  const where = [...new Set(paths.map((p) => world.owner(model, p)).filter(Boolean))], unit = scene.units.get(ev.who);
  const color = unit ? unit.color : ev.who === 'commander' ? C.white : C.rose;
  if (ev.who !== 'commander') hud.say(ev.who, `wrote ${paths.length === 1 ? paths[0].split('/').pop() : (ev.touched_count || paths.length) + ' records'} · epoch ${ev.epoch}`, color);
  where.slice(0, 4).forEach((id) => { scene.pulse(id, color); if (unit) scene.visit(ev.who, id, 6); });
}

// ------------------------------------------------------------------ replay: the dated history as a time-lapse
function toggleReplay() {
  if (replay) return endReplay('Replay stopped');
  const steps = model.tasks.filter((t) => t.when).sort((a, b) => a.when.localeCompare(b.when));
  if (!steps.length) return;
  setLayer('surface'); select([]); scene.flyTo(4, 0, 128);
  for (const b of scene.buildings.values()) scene.setBuilt(b.id, b.id === 'harness', true);
  replay = { steps, i: 0, wait: 1.6 }; $('#replay-btn').classList.add('on'); refresh();
  hud.say('replay', `${steps.length} dated tasks, ${steps[0].when} to ${steps[steps.length - 1].when}`, C.cyan);
}
function stepReplay() {
  const t = replay.steps[replay.i++]; if (!t) return endReplay('Replay complete');
  const b = scene.buildings.get(t.project), sealed = t.layer === 'sealed';
  hud.ticker(t.when.replaceAll('-', ' · '), replay.i / replay.steps.length);
  if (b && b.riseGoal === 0) { scene.setBuilt(b.id, true); if (!sealed) { scene.pulse(b.id, b.data.color, 1.6); hud.alert('Founded · ' + b.data.title, b.data.color); } }
  else if (b && !sealed) scene.pulse(b.id, STATUS[shown(t)].color);
  if (t.by) scene.visit(t.by, t.project, 2.6);
  hud.say(t.by || 'you', `${t.title}${sealed ? ' · sealed' : ''}`, sealed ? C.violet : scene.units.get(t.by)?.color || C.white);
}
function endReplay(text) {
  replay = null; hud.ticker(null); $('#replay-btn').classList.remove('on');
  for (const b of scene.buildings.values()) scene.setBuilt(b.id, true);
  hud.alert(text, C.cyan); refresh();
}

// ------------------------------------------------------------------ keys
function openWeft(taskId) {
  if (!weft) return hud.alert('The weft is not built yet', C.amber);
  if (weft.isOpen) return weft.close();
  weft.open(model, typeof taskId === 'string' ? taskId : state.taskId || model.tasks.find((t) => t.status === 'active')?.id);
}
function onKey(ev) {
  if (ev.target.closest?.('input,textarea') || ev.metaKey || ev.ctrlKey) return;
  if (weft?.isOpen) { if (ev.key.toLowerCase() === 't') { weft.close(); ev.preventDefault(); } return; }
  if (ev.key === 'Escape') { if (hud.modal) { if (!hud.hotkey('Escape')) refresh(); } else select([]); return; }
  if (hud.hotkey(ev.key)) ev.preventDefault();
}

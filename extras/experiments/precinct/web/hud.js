// The console: top bar, minimap, selection panel, command card, comms.
import { C, STATUS, shown, FAMILY_COLOR } from './palette.js';

const $ = (s) => document.querySelector(s);
const esc = (s) => String(s ?? '').replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
const ORDER = ['active', 'open', 'locked', 'idea', 'done'];
const hash = (s) => { let h = 7; for (const c of String(s)) h = (h * 31 + c.charCodeAt(0)) >>> 0; return h; };

export function createHud(on) {
  const sel = $('#sel'), card = $('#card'), log = $('#log'), tipEl = $('#tip'), alertEl = $('#alert'), boxEl = $('#box');
  const mini = $('#mini canvas'), mg = mini.getContext('2d');
  let hotkeys = new Map(), portrait = null, alertTimer = 0, modal = false;

  // ---------------------------------------------------------------- top bar
  function setModel(model) {
    $('#owner').textContent = `${model.harness.owner || 'unclaimed'} · node ${model.harness.node || '0x11'}`;
    const tally = { done: 0, active: 0, open: 0, locked: 0, idea: 0 }; for (const t of model.tasks) tally[shown(t)]++;
    const res = (label, html, title) => `<div class="res" title="${esc(title)}"><label>${label}</label><b>${html}</b></div>`;
    $('#stock').innerHTML =
      res('Hands', `<i style="color:${C.amber}">${model.counts.working}</i><i style="color:${C.dim}">/ ${model.counts.hands}</i>`, 'working / all hands under /agent') +
      res('Weft', ORDER.map((s) => `<i style="color:${STATUS[s].color}">${STATUS[s].icon}${tally[s]}</i>`).join(''), 'in progress, available, locked, ideas, done') +
      res('Memories', `<i style="color:${C.gold}">${model.counts.memories}</i>`, 'memory notes kept as records') +
      res('Skills', `<i style="color:${C.gold}">${model.counts.skills}</i>`, 'skills on the steles') +
      res('Sealed', `<i style="color:${C.violet}">${model.tasks.filter((t) => t.layer === 'sealed').length + model.projects.filter((p) => p.layer === 'sealed').length}</i>`, 'records in the undercroft');
    const link = $('#link'); link.classList.toggle('off', !model.live);
    link.textContent = model.live ? `LIVE · epoch ${model.epoch}` : 'SNAPSHOT · world offline'; link.title = model.offline || 'reading /user/harness over MCP';
  }
  function layer(next) {
    document.body.classList.toggle('under', next === 'under');
    for (const b of document.querySelectorAll('#layer button')) b.classList.toggle('on', b.dataset.layer === next);
  }
  for (const b of document.querySelectorAll('#layer button')) b.onclick = () => on.layer(b.dataset.layer);
  $('#weft-btn').onclick = () => on.weft(); $('#replay-btn').onclick = () => on.replay();

  // ---------------------------------------------------------------- selection panel
  const row = (t, picked) => { const s = shown(t); return `<button class="row ${s}${picked ? ' on' : ''}" style="--s:${STATUS[s].color}" data-task="${esc(t.id)}"><i>${STATUS[s].icon}</i><span>${esc(t.title)}</span><time>${esc(t.when ? t.when.slice(5) : '')}</time></button>`; };
  const sortTasks = (tasks) => [...tasks].sort((a, b) => ORDER.indexOf(shown(a)) - ORDER.indexOf(shown(b)) || (b.when || '').localeCompare(a.when || ''));

  function setSelection(state, model) {
    const list = state.entities; portrait = null; sel.className = 'panel';
    if (!list.length) { sel.classList.add('empty'); sel.innerHTML = 'Select a building or a hand'; return; }
    const e = list[0];
    if (e.type === 'unit' && list.length > 1) {
      sel.innerHTML = `<div class="portrait"><canvas width="224" height="224"></canvas><p>${list.length} hands</p></div><div><h2>${list.length} hands</h2><p class="sub">right-click a building to station them</p></div><div class="list"><h4>Selected</h4>${list.map((u) => `<button class="row" style="--s:${u.color}" data-unit="${esc(u.id)}"><i>●</i><span>${esc(u.data.title)}</span><time>${esc(u.data.status)}</time></button>`).join('')}</div>`;
      portrait = { g: sel.querySelector('canvas').getContext('2d'), seed: 3, color: C.amber, kind: 'unit' };
    } else if (e.type === 'unit') {
      const a = e.data, task = model.tasks.find((t) => t.id === a.task), station = model.projects.find((p) => p.id === a.station);
      const did = sortTasks(model.tasks.filter((t) => t.by === a.id));
      sel.innerHTML = `<div class="portrait"><canvas width="224" height="224"></canvas><p>/agent/${esc(a.id)}</p></div>
        <div style="--c:${e.color}"><h2>${esc(a.title)}</h2><p class="sub">${esc(a.model || 'hand')} · ${esc(a.family)}</p><p class="sum">${esc(a.note || '')}</p>
          <div class="stats"><span>status <b style="color:${a.status === 'working' ? C.amber : C.dim}">${esc(a.status)}</b></span><span>station <b>${esc(station?.title || a.station || 'none')}</b></span>${a.last ? `<span>last <b>${esc(a.last)}</b></span>` : ''}</div>
          ${task ? `<div class="detail">Working on <b>${esc(task.title)}</b><em>${esc(task.summary)}</em></div>` : ''}</div>
        <div class="list"><h4>Record · ${did.length} tasks</h4>${did.map((t) => row(t, false)).join('') || '<p class="sub">No task names this hand.</p>'}</div>`;
      portrait = { g: sel.querySelector('canvas').getContext('2d'), seed: hash(a.id), color: e.color, kind: 'unit' };
    } else if (e.type === 'building') {
      const p = e.data, tasks = sortTasks(e.tasks), picked = model.tasks.find((t) => t.id === state.taskId);
      const mem = model.memories.filter((m) => m.project === p.id), skills = model.skills.filter((k) => k.serves?.includes(p.id)), hands = model.agents.filter((a) => a.station === p.id);
      const tl = e.tally || {};
      sel.innerHTML = `<div class="portrait"><canvas width="224" height="224"></canvas><p>${esc(p.form)} · ${p.layer === 'sealed' ? 'sealed' : 'open'}</p>
          <div class="chips">${hands.map((h) => `<span class="chip" style="border-color:${FAMILY_COLOR[h.family] || C.dim};color:${FAMILY_COLOR[h.family] || C.dim}">${esc(h.title)}</span>`).join('')}</div></div>
        <div style="--c:${p.color}"><h2>${esc(p.title)}</h2><p class="sub">${esc([p.kind === 'tasktype' ? 'task type' : p.kind === 'harness' ? 'harness' : 'project', p.repo, p.beneath ? 'beneath ' + p.beneath : ''].filter(Boolean).join(' · '))}</p>
          <p class="sum">${esc(p.summary || '')}</p>
          <div class="stats">${ORDER.filter((s) => tl[s]).map((s) => `<span style="color:${STATUS[s].color}">${STATUS[s].icon} <b>${tl[s]}</b> ${STATUS[s].label.toLowerCase()}</span>`).join('')}</div>
          <div class="detail">${picked ? `<b style="color:${STATUS[shown(picked)].color}">${esc(picked.title)}</b> ${esc(picked.summary)}<em>${esc([picked.when, picked.by && 'by ' + picked.by, picked.source, picked.after.length && 'after ' + picked.after.join(', ')].filter(Boolean).join(' · '))}</em>`
            : [...mem.map((m) => `<span class="chip${m.layer === 'sealed' ? ' sealed' : ''}" title="${esc(m.summary)}">◈ ${esc(m.title)}</span>`), ...skills.map((k) => `<span class="chip" title="${esc(k.summary)}">⌘ ${esc(k.title)}</span>`)].join(' ') || '<em>No memories or skills attached.</em>'}</div></div>
        <div class="list"><h4>Queue · ${tasks.length}</h4>${tasks.map((t) => row(t, t.id === state.taskId)).join('') || '<p class="sub">Nothing queued. Press N to add a task.</p>'}</div>`;
      portrait = { g: sel.querySelector('canvas').getContext('2d'), seed: hash(p.id), color: p.color, kind: 'building' };
    } else {
      const d = e.data || {}, isSkill = e.type === 'skill';
      sel.innerHTML = `<div class="portrait"><canvas width="224" height="224"></canvas><p>${isSkill ? 'skill' : 'outpost'}</p></div>
        <div style="--c:${isSkill ? C.gold : C.steel}"><h2>${esc(d.title || e.id)}</h2><p class="sub">${esc(isSkill ? d.source : `${d.owner} · ${d.head}`)}</p><p class="sum">${esc(isSkill ? d.summary : d.headline)}</p>
          <div class="stats">${isSkill ? `<span>serves <b>${esc((d.serves || []).join(', '))}</b></span>` : `<span>synced <b>${esc(d.synced)}</b></span><span><b>${esc(d.state)}</b></span>`}</div></div><div class="list"><h4>${isSkill ? 'Doctrine' : 'Allied structure'}</h4><p class="sub">${isSkill ? 'A skill any hand can load.' : 'A sibling repository. Not part of this precinct.'}</p></div>`;
      portrait = { g: sel.querySelector('canvas').getContext('2d'), seed: hash(e.id), color: isSkill ? C.gold : C.steel, kind: 'building' };
    }
    for (const b of sel.querySelectorAll('[data-task]')) { b.onclick = () => on.task(b.dataset.task); b.ondblclick = () => on.weft(b.dataset.task); }
    for (const b of sel.querySelectorAll('[data-unit]')) b.onclick = () => on.unit(b.dataset.unit);
  }

  function drawPortrait(t) {
    if (!portrait) return; const { g, seed, color, kind } = portrait, W = 224, c = W / 2;
    g.fillStyle = '#03050b'; g.fillRect(0, 0, W, W);
    const grad = g.createRadialGradient(c, c, 4, c, c, c); grad.addColorStop(0, color + '55'); grad.addColorStop(1, 'transparent'); g.fillStyle = grad; g.fillRect(0, 0, W, W);
    g.strokeStyle = color; g.shadowColor = color; g.shadowBlur = 10;
    if (kind === 'unit') {
      for (let i = 0; i < 3; i++) { g.lineWidth = 2 - i * 0.5; g.globalAlpha = 0.9 - i * 0.25; g.beginPath(); g.ellipse(c, c, 34 + i * 22, (34 + i * 22) * Math.abs(Math.cos(t * (0.5 + i * 0.2) + seed + i)), t * 0.3 * (i % 2 ? -1 : 1) + i, 0, 6.283); g.stroke(); }
      g.globalAlpha = 1; g.fillStyle = '#fff'; g.beginPath(); g.arc(c, c, 13 + Math.sin(t * 5) * 2, 0, 6.283); g.fill();
    } else {
      const n = 3 + seed % 5;
      for (let k = 0; k < 4; k++) { const r = 26 + k * 20, rot = t * (0.3 - k * 0.14) * (k % 2 ? -1 : 1) + seed; g.lineWidth = k === 0 ? 3 : 1.4; g.globalAlpha = 1 - k * 0.2; g.beginPath(); for (let i = 0; i <= n; i++) { const a = rot + i / n * 6.283; g[i ? 'lineTo' : 'moveTo'](c + Math.cos(a) * r, c + Math.sin(a) * r); } g.stroke(); }
      g.globalAlpha = 0.5; for (let i = 0; i < n; i++) { const a = t * 0.3 + seed + i / n * 6.283; g.beginPath(); g.moveTo(c + Math.cos(a) * 26, c + Math.sin(a) * 26); g.lineTo(c + Math.cos(a) * 96, c + Math.sin(a) * 96); g.stroke(); }
      g.globalAlpha = 1; g.fillStyle = color; g.beginPath(); g.arc(c, c, 8 + Math.sin(t * 3) * 2, 0, 6.283); g.fill();
    }
    g.shadowBlur = 0; g.globalAlpha = 0.14; g.fillStyle = '#000'; for (let y = 0; y < W; y += 4) g.fillRect(0, y, W, 2);
    g.globalAlpha = 0.22; g.fillStyle = color; g.fillRect(0, (t * 60) % W, W, 3); g.globalAlpha = 1;
  }

  // ---------------------------------------------------------------- command card
  function setCard(buttons) {
    modal = false; hotkeys = new Map(); card.innerHTML = '';
    for (let i = 0; i < 12; i++) {
      const b = buttons[i];
      if (!b) { const d = document.createElement('div'); d.className = 'blank'; card.appendChild(d); continue; }
      const el = document.createElement('button'); el.innerHTML = `<kbd>${esc(b.key)}</kbd><b>${b.glyph}</b><span>${esc(b.label)}</span>`; el.disabled = !!b.disabled; el.title = b.title || b.label;
      el.onclick = b.run; card.appendChild(el); if (!b.disabled) hotkeys.set(b.key.toUpperCase(), b.run);
    }
  }
  function ask(labelText, hint, done) {
    modal = true; hotkeys = new Map();
    card.innerHTML = `<form><label>${esc(labelText)}</label><input maxlength="80" autocomplete="off" spellcheck="false"><p>${esc(hint)}</p></form>`;
    const input = card.querySelector('input'); input.focus();
    card.querySelector('form').onsubmit = (ev) => { ev.preventDefault(); const v = input.value.trim(); done(v || null); };
    input.onkeydown = (ev) => { ev.stopPropagation(); if (ev.key === 'Escape') done(null); };
  }
  function pick(title, options, done) {
    modal = true; hotkeys = new Map();
    card.innerHTML = `<div class="pick"><h4>${esc(title)} · Esc cancels</h4>${options.map((o, i) => `<button class="row" style="--s:${o.color}" data-i="${i}"><i>●</i><span>${esc(o.label)}</span><time>${esc(o.sub || '')}</time></button>`).join('')}</div>`;
    for (const b of card.querySelectorAll('[data-i]')) b.onclick = () => done(options[+b.dataset.i]);
    hotkeys.set('ESCAPE', () => done(null));
  }
  const hotkey = (key) => { const run = hotkeys.get(key.toUpperCase()); if (run) { run(); return true; } return false; };

  // ---------------------------------------------------------------- comms
  function say(who, text, color = C.cyan) {
    const li = document.createElement('li'); li.style.setProperty('--c', color);
    li.innerHTML = `<time>${new Date().toTimeString().slice(0, 8)}</time><b>${esc(who)}</b> ${esc(text)}`;
    log.prepend(li); while (log.children.length > 10) log.lastChild.remove();
  }
  function alert(text, color = C.jade) {
    alertEl.textContent = text; alertEl.style.setProperty('--c', color); alertEl.classList.add('on');
    clearTimeout(alertTimer); alertTimer = setTimeout(() => alertEl.classList.remove('on'), 2800);
  }
  function ticker(text, progress) {
    const el = $('#ticker'); el.style.display = text ? 'block' : 'none';
    if (text) { el.querySelector('b').textContent = text; el.querySelector('i').style.setProperty('--p', Math.round(progress * 100) + '%'); }
  }
  function tip(e, x, y) {
    if (!e) { tipEl.style.display = 'none'; return; }
    const d = e.data || {}; let color = d.color || C.cyan, body = '', foot = '';
    if (e.type === 'unit') { color = e.color; body = `${d.model || 'hand'} · ${d.status}`; foot = d.note || ''; }
    else if (e.type === 'building') { body = d.summary || ''; foot = ORDER.filter((s) => e.tally?.[s]).map((s) => `${STATUS[s].icon}${e.tally[s]}`).join('  '); }
    else if (e.type === 'skill') { color = C.gold; body = d.summary; foot = 'skill'; }
    else { color = C.steel; body = `${d.owner} · ${d.headline}`; foot = d.state; }
    tipEl.style.setProperty('--c', color); tipEl.innerHTML = `<b>${esc(d.title || e.id)}</b><span>${esc(body)}</span><em>${esc(foot)}</em>`;
    tipEl.style.display = 'block'; tipEl.style.left = Math.min(x + 16, innerWidth - 320) + 'px'; tipEl.style.top = Math.max(60, y - 10 - tipEl.offsetHeight) + 'px';
  }
  function box(x0, y0, x1, y1, done) {
    if (done) { boxEl.style.display = 'none'; return; }
    Object.assign(boxEl.style, { display: 'block', left: Math.min(x0, x1) + 'px', top: Math.min(y0, y1) + 'px', width: Math.abs(x1 - x0) + 'px', height: Math.abs(y1 - y0) + 'px' });
  }

  // ---------------------------------------------------------------- minimap
  const EXTENT = 132, MS = 440, mp = (v) => MS / 2 + v * (MS / 2 / EXTENT);
  function drawMini(scene, model, selection) {
    const under = scene.layer === 'under', tint = under ? C.violet : C.cyan;
    mg.fillStyle = '#04060d'; mg.fillRect(0, 0, MS, MS);
    mg.beginPath(); for (let i = 0; i <= 96; i++) { const a = i / 96 * 6.283, r = scene.edgeR(a); mg[i ? 'lineTo' : 'moveTo'](mp(Math.cos(a) * r), mp(Math.sin(a) * r)); }
    mg.fillStyle = under ? '#0d0a1c' : '#0a1122'; mg.fill(); mg.strokeStyle = tint; mg.globalAlpha = 0.6; mg.lineWidth = 2; mg.stroke(); mg.globalAlpha = 1;
    mg.strokeStyle = C.verm; mg.globalAlpha = 0.5; mg.lineWidth = 1.5; mg.beginPath(); mg.arc(mp(0), mp(0), 13.8 * MS / 2 / EXTENT, 0, 6.283); mg.stroke(); mg.globalAlpha = 1;
    for (const b of scene.buildings.values()) {
      const here = (b.layer === 'sealed') === under, s = b.id === 'harness' ? 16 : 11;
      if (here && b.conduit) { mg.strokeStyle = b.data.color; mg.globalAlpha = 0.25; mg.lineWidth = 1; mg.beginPath(); mg.moveTo(mp(0), mp(0)); mg.lineTo(mp(b.x), mp(b.z)); mg.stroke(); }
      mg.globalAlpha = here ? 1 : 0.22; mg.fillStyle = mg.strokeStyle = b.data.color;
      if (here) mg.fillRect(mp(b.x) - s / 2, mp(b.z) - s / 2, s, s); else mg.strokeRect(mp(b.x) - s / 2, mp(b.z) - s / 2, s, s);
      if (selection.includes(b)) { mg.globalAlpha = 1; mg.strokeStyle = '#fff'; mg.lineWidth = 2; mg.strokeRect(mp(b.x) - s / 2 - 4, mp(b.z) - s / 2 - 4, s + 8, s + 8); }
    }
    mg.globalAlpha = 0.8; mg.fillStyle = C.steel; for (const e of scene.extras) if (e.type === 'outpost') { mg.save(); mg.translate(mp(e.x), mp(e.z)); mg.rotate(0.785); mg.fillRect(-4, -4, 8, 8); mg.restore(); }
    for (const u of scene.units.values()) { if ((u.layer === 'sealed') !== under) continue; mg.globalAlpha = 1; mg.fillStyle = u.color; mg.beginPath(); mg.arc(mp(u.pos.x), mp(u.pos.z), selection.includes(u) ? 6 : 4, 0, 6.283); mg.fill(); if (u.data.status === 'working') { mg.strokeStyle = '#fff'; mg.lineWidth = 1.5; mg.stroke(); } }
    const corners = scene.corners(); mg.globalAlpha = 0.9; mg.strokeStyle = '#fff'; mg.lineWidth = 1.5;
    if (corners.every(Boolean)) { mg.beginPath(); corners.forEach((p, i) => mg[i ? 'lineTo' : 'moveTo'](mp(Math.max(-260, Math.min(260, p.x))), mp(Math.max(-260, Math.min(260, p.z))))); mg.closePath(); mg.stroke(); }
    else { mg.beginPath(); mg.arc(mp(scene.rig.x), mp(scene.rig.z), 10, 0, 6.283); mg.stroke(); }
    mg.globalAlpha = 1;
  }
  const jump = (ev) => { const b = mini.getBoundingClientRect(); on.minimap(((ev.clientX - b.left) / b.width - 0.5) * 2 * EXTENT, ((ev.clientY - b.top) / b.height - 0.5) * 2 * EXTENT); };
  mini.onpointerdown = (ev) => { mini.setPointerCapture(ev.pointerId); jump(ev); mini.onpointermove = jump; };
  mini.onpointerup = () => { mini.onpointermove = null; };

  return {
    setModel, setSelection, setCard, ask, pick, hotkey, say, alert, ticker, tip, box, layer, drawMini, drawPortrait,
    get modal() { return modal; },
    boot(text) { if (text) $('#boot-line').textContent = text; else $('#boot').classList.add('gone'); },
  };
}

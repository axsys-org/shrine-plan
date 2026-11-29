// The Weft: Precinct's research tree. Tasks are nodes, prerequisites are threads, each project
// keeps a lane, and columns run left to right by dependency depth.
import { C, STATUS, shown } from './palette.js';

// World geometry, in px at zoom 1.
const NODE_W = 220, NODE_H = 42, CHAMFER = 9, CELL = 30, TEXT_X = 38, TEXT_W = NODE_W - TEXT_X - 8;
const COL_GAP = 100, ROW_GAP = 26, LANE_PAD = 18;
const PAD_L = 36, PAD_R = 96, PAD_T = 24, PAD_B = 48;
const PITCH_X = NODE_W + COL_GAP, PITCH_Y = NODE_H + ROW_GAP;
const TURN = 36, CROWD = 120;            // routing costs: one bend, one stranger on the same track

// Screen furniture, in CSS px.
const GUTTER = 196, RULER = 22, EDGE = 20;
const ZOOM_MIN = 0.35, ZOOM_MAX = 1.8;
const STAGGER = 55;                      // ms between columns as the tree weaves in

const SANS = "'Avenir Next Condensed', 'DIN Condensed', 'Helvetica Neue', sans-serif";
const MONO = "ui-monospace, 'SF Mono', Menlo, monospace";
const FONT = {
  title: `500 13px ${SANS}`, hand: `500 10.5px ${SANS}`, state: `600 9px ${SANS}`, date: `9px ${MONO}`, glyph: `14px ${SANS}`,
  lane: `600 12.5px ${SANS}`, tag: `600 8.5px ${SANS}`, count: `10px ${MONO}`, tier: `9px ${MONO}`,
};
const STATES = ['done', 'active', 'open', 'locked', 'idea'];
const THREAD = {
  done: { color: C.jade, alpha: 0.58, width: 1.3, halo: 0.12, dash: null },      // into a finished task
  live: { color: C.cyan, alpha: 0.85, width: 1.4, halo: 0.16, dash: null },      // into an active or available task
  dim: { color: STATUS.locked.color, alpha: 0.62, width: 1.1, halo: 0, dash: [5, 5] },   // into a locked task or an idea
};
const TOKENS = {
  '--weft-bg': C.bg, '--weft-ink': C.ink, '--weft-line': C.line, '--weft-text': C.text, '--weft-dim': C.dim, '--weft-cyan': C.cyan,
  '--weft-jade': C.jade, '--weft-amber': C.amber, '--weft-violet': C.violet, '--weft-white': C.white, '--weft-steel': C.steel,
};
const TAU = Math.PI * 2, NONE = [];

const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const ease = (t) => 1 - (1 - t) ** 3;
const TEXT_FORM = String.fromCharCode(0xfe0e);                 // variation selector 15: draw a glyph as text, never emoji
const glyphOf = (state) => STATUS[state].icon + TEXT_FORM;
const afterOf = (task) => (Array.isArray(task.after) ? task.after : String(task.after || '').split(/\s+/).filter(Boolean));
const stateOf = (task) => { const state = shown(task); return STATUS[state] ? state : 'open'; };

const tints = new Map();
function rgba(hex, alpha) {
  const key = hex + alpha;
  if (!tints.has(key)) {
    const m = /^#?([0-9a-f]{3}|[0-9a-f]{6})$/i.exec(hex || '');
    if (!m) return hex;
    const h = m[1].length === 3 ? m[1].replace(/./g, '$&$&') : m[1], n = parseInt(h, 16);
    tints.set(key, `rgba(${n >> 16},${(n >> 8) & 255},${n & 255},${alpha})`);
  }
  return tints.get(key);
}

function roman(n) {
  let out = '';
  for (const [value, mark] of [[10, 'X'], [9, 'IX'], [5, 'V'], [4, 'IV'], [1, 'I']]) while (n >= value) { out += mark; n -= value; }
  return out;
}

// ---------------------------------------------------------------------------------------------
// Layout: pure, no DOM.
//   nodes  Map(id -> {x, y, w, h, depth, lane, row})   lane indexes `lanes`
//   lanes  [{project, y, h, layer, rows, total, done}] open projects first, then sealed, in model order
//   edges  [{from, to, segs}]                          each seg a cubic [x0, y0, x1, y1, x2, y2, x3, y3]
// ---------------------------------------------------------------------------------------------
export function layout(model) {
  const tasks = [], byId = new Map();
  for (const t of model?.tasks || []) if (t && t.id != null && !byId.has(t.id)) { byId.set(t.id, t); tasks.push(t); }

  // One lane per project; a task filed under an unknown project still gets a lane.
  const lanes = [], laneOf = new Map();
  const claim = (id, layer) => {
    if (!laneOf.has(id)) {
      const lane = { project: id, layer: layer === 'sealed' ? 'sealed' : 'open', y: 0, h: 0, rows: 1, total: 0, done: 0, cols: new Map() };
      laneOf.set(id, lane); lanes.push(lane);
    }
    return laneOf.get(id);
  };
  for (const p of model?.projects || []) if (p && p.id != null) claim(p.id, p.layer);
  for (const t of tasks) claim(t.project ?? '', t.layer);
  lanes.sort((a, b) => (a.layer === 'sealed') - (b.layer === 'sealed'));
  lanes.forEach((lane, i) => { lane.index = i; });

  // Depth: the longest path from a root. An edge that would close a cycle is dropped.
  const pre = new Map(), depth = new Map(), walking = new Set();
  for (const t of tasks) pre.set(t.id, [...new Set(afterOf(t).filter((id) => id !== t.id && byId.has(id)))]);
  const sink = (id) => {
    if (depth.has(id)) return depth.get(id);
    walking.add(id);
    let d = 0;
    const kept = [];
    for (const p of pre.get(id)) if (!walking.has(p)) { kept.push(p); d = Math.max(d, sink(p) + 1); }
    pre.set(id, kept); walking.delete(id); depth.set(id, d);
    return d;
  };
  for (const t of tasks) sink(t.id);

  // Seat each task in its lane's column, one row per task that shares the depth.
  const info = new Map();
  for (const t of tasks) {
    const lane = laneOf.get(t.project ?? ''), d = depth.get(t.id);
    const n = { id: t.id, depth: d, lane: lane.index, row: 0, want: 0, pre: pre.get(t.id), post: [] };
    info.set(t.id, n);
    if (!lane.cols.has(d)) lane.cols.set(d, []);
    lane.cols.get(d).push(n);
    lane.total++; if (t.status === 'done') lane.done++;
  }
  for (const n of info.values()) for (const p of n.pre) info.get(p).post.push(n.id);
  for (const lane of lanes) for (const col of lane.cols.values()) { lane.rows = Math.max(lane.rows, col.length); col.forEach((n, i) => { n.row = i; }); }

  // Pull each task toward the row of its neighbours in the lane, sweeping down the columns and back,
  // so a chain runs straight and a fan opens around its stem.
  const near = (ids, n) => {
    let sum = 0, count = 0;
    for (const id of ids) { const m = info.get(id); if (m.lane === n.lane) { sum += m.row; count++; } }
    return count ? sum / count : null;
  };
  const toward = (n, rows) => {            // no neighbour in the lane: lean toward the lanes it connects to
    let lean = 0, count = 0;
    for (const id of n.pre.concat(n.post)) { lean += Math.sign(info.get(id).lane - n.lane); count++; }
    return count && lean ? (lean > 0 ? rows - 1 : 0) : null;
  };
  for (let sweep = 0; sweep < 5; sweep++) {
    const down = sweep % 2 === 0;
    for (const lane of lanes) {
      if (lane.rows < 2) continue;
      const order = [...lane.cols.keys()].sort((a, b) => (down ? a - b : b - a));
      for (const d of order) {
        const col = lane.cols.get(d);
        for (const n of col) n.want = near(down ? n.pre : n.post, n) ?? near(down ? n.post : n.pre, n) ?? toward(n, lane.rows) ?? n.row;
        seat(col, lane.rows);
      }
    }
  }

  let y = PAD_T, deepest = 0;
  for (const lane of lanes) { lane.y = y; lane.h = LANE_PAD * 2 + lane.rows * NODE_H + (lane.rows - 1) * ROW_GAP; y += lane.h; }
  const nodes = new Map();
  for (const t of tasks) {
    const n = info.get(t.id), lane = lanes[n.lane];
    nodes.set(t.id, { x: PAD_L + n.depth * PITCH_X, y: lane.y + LANE_PAD + n.row * PITCH_Y, w: NODE_W, h: NODE_H, depth: n.depth, lane: n.lane, row: n.row });
    deepest = Math.max(deepest, n.depth);
  }

  return {
    nodes,
    lanes: lanes.map((l) => ({ project: l.project, y: l.y, h: l.h, layer: l.layer, rows: l.rows, total: l.total, done: l.done })),
    edges: route(info, nodes, lanes),
    width: PAD_L + (deepest + 1) * NODE_W + deepest * COL_GAP + PAD_R,
    height: y + PAD_B,
  };
}

// Give a column's tasks distinct rows, keeping their order and staying as near their wanted rows as the lane allows.
function seat(col, rows) {
  const order = col.map((n, i) => ({ n, i })).sort((a, b) => a.n.want - b.n.want || a.n.row - b.n.row || a.i - b.i).map((o) => o.n);
  const count = order.length, cost = [], back = [];
  for (let i = 0; i < count; i++) {
    cost.push(new Array(rows).fill(Infinity)); back.push(new Array(rows).fill(-1));
    for (let r = i; r <= rows - (count - i); r++) {
      const here = (r - order[i].want) ** 2;
      if (i === 0) { cost[i][r] = here; continue; }
      let low = Infinity, arg = -1;
      for (let q = i - 1; q < r; q++) if (cost[i - 1][q] < low) { low = cost[i - 1][q]; arg = q; }
      cost[i][r] = low + here; back[i][r] = arg;
    }
  }
  let row = 0, low = Infinity;
  for (let r = 0; r < rows; r++) if (cost[count - 1][r] < low) { low = cost[count - 1][r]; row = r; }
  for (let i = count - 1; i >= 0; i--) { order[i].row = row; row = back[i][row]; }
}

// Threads. Between neighbouring columns a thread is one S-curve across the gap. A longer thread bends
// onto a horizontal track that no node sits on, runs past the columns between, and bends into its target.
function route(info, nodes, lanes) {
  const held = new Set();                  // row centres that hold a node, by column
  for (const n of nodes.values()) held.add(n.depth + ':' + (n.y + NODE_H / 2));
  const tracks = [];
  for (const lane of lanes) {
    for (const off of [-7, 7]) tracks.push({ y: lane.y + off, row: false, bias: 6 });
    for (let r = 0; r < lane.rows; r++) {
      const top = lane.y + LANE_PAD + r * PITCH_Y;
      tracks.push({ y: top + NODE_H / 2, row: true, bias: 0 });
      if (r < lane.rows - 1) for (const off of [0, -7, 7]) tracks.push({ y: top + NODE_H + ROW_GAP / 2 + off, row: false, bias: off ? 20 : 0 });
    }
  }
  if (lanes.length) { const last = lanes[lanes.length - 1]; tracks.push({ y: last.y + last.h + 7, row: false, bias: 6 }); }

  const curve = (x0, y0, x3, y3) => { const c = (x3 - x0) * 0.55; return [x0, y0, x0 + c, y0, x3 - c, y3, x3, y3]; };
  const edges = [];
  for (const n of info.values()) for (const p of n.pre) edges.push({ from: p, to: n.id, segs: null });
  const span = (e) => info.get(e.to).depth - info.get(e.from).depth;
  const order = edges.map((_, i) => i).sort((a, b) => span(edges[a]) - span(edges[b]) || a - b);
  const runs = new Map();                  // track y -> the runs laid along it
  for (const i of order) {
    const e = edges[i], a = nodes.get(e.from), b = nodes.get(e.to);
    const sx = a.x + NODE_W, sy = a.y + NODE_H / 2, tx = b.x, ty = b.y + NODE_H / 2;
    if (b.depth - a.depth < 2) { e.segs = [curve(sx, sy, tx, ty)]; continue; }
    const c0 = a.depth + 1, c1 = b.depth - 1;
    let pick = null, low = Infinity;
    for (const t of tracks) {
      if (t.row) { let blocked = false; for (let c = c0; c <= c1 && !blocked; c++) blocked = held.has(c + ':' + t.y); if (blocked) continue; }
      let cost = Math.abs(t.y - sy) + Math.abs(t.y - ty) * 1.001 + (t.y === sy ? 0 : TURN) + (t.y === ty ? 0 : TURN) + t.bias;
      for (const r of runs.get(t.y) || []) if (r.c0 <= c1 && c0 <= r.c1 && r.from !== e.from && r.to !== e.to) cost += CROWD;
      if (cost < low) { low = cost; pick = t; }
    }
    const x1 = a.x + PITCH_X, x2 = b.x - COL_GAP, third = (x2 - x1) / 3, ry = pick.y;
    e.segs = [curve(sx, sy, x1, ry), [x1, ry, x1 + third, ry, x2 - third, ry, x2, ry], curve(x2, ry, tx, ty)];
    if (!runs.has(ry)) runs.set(ry, []);
    runs.get(ry).push({ c0, c1, from: e.from, to: e.to });
  }
  return edges;
}

// ---------------------------------------------------------------------------------------------
// The overlay.
// ---------------------------------------------------------------------------------------------
function el(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text != null) node.textContent = text;
  return node;
}

export function createWeft(host, { onSelect, onFocus } = {}) {
  host.classList.add('weft-host');
  for (const [name, value] of Object.entries(TOKENS)) host.style.setProperty(name, value);

  // ---- DOM: canvas, header strip, tooltip card -------------------------------------------------
  const canvas = el('canvas', 'weft-canvas');
  const ctx = canvas.getContext('2d');

  const header = el('div', 'weft-header');
  const counts = el('div', 'weft-counts'), tally = {};
  for (const state of STATES) {
    const item = el('span', 'weft-count'), glyph = el('span', 'weft-glyph', glyphOf(state));
    glyph.style.color = STATUS[state].color;
    tally[state] = el('span', 'weft-num', '0');
    item.append(glyph, tally[state], el('span', 'weft-label', STATUS[state].label));
    counts.append(item);
  }
  const legend = el('div', 'weft-legend');
  legend.append(el('span', 'weft-legend-head', 'Threads'));
  for (const [kind, label, color] of [['solid', 'done', C.jade], ['solid', 'ready', C.cyan], ['dashed', 'locked', STATUS.locked.color], ['bead', 'in progress', C.cyan], ['band', 'sealed lane', C.violet]]) {
    const key = el('span', 'weft-key'), swatch = el('i', 'weft-swatch weft-swatch-' + kind);
    swatch.style.color = color;
    key.append(swatch, el('span', '', label));
    legend.append(key);
  }
  const closeButton = el('button', 'weft-close');
  closeButton.type = 'button'; closeButton.title = 'Close (Esc)'; closeButton.setAttribute('aria-label', 'Close the Weft');
  closeButton.append(el('span', 'weft-close-label', 'Close'), el('span', 'weft-close-x', '✕'));
  header.append(el('div', 'weft-title', 'THE WEFT'), counts, legend,
    el('div', 'weft-hint', 'drag to pan · wheel to zoom · double-click to visit · Esc to close'), closeButton);

  const tip = el('div', 'weft-tip');
  tip.setAttribute('role', 'tooltip');
  const tipStatus = el('div', 'weft-tip-status'), tipGlyph = el('span', 'weft-glyph'), tipLabel = el('span', 'weft-tip-label'), tipSeal = el('span', 'weft-tag', 'Sealed');
  tipStatus.append(tipGlyph, tipLabel, tipSeal);
  const tipTitle = el('div', 'weft-tip-title'), tipRows = el('div', 'weft-tip-rows'), tipSummary = el('div', 'weft-tip-summary');
  const tipRow = (name) => { const key = el('span', 'weft-tip-key', name), value = el('span', 'weft-tip-value'); tipRows.append(key, value); return { key, value }; };
  const rowProject = tipRow('Project'), rowDate = tipRow('Date'), rowHand = tipRow('Hand'), rowSource = tipRow('Source'), rowWait = tipRow('Waiting on');
  const projectDot = el('i', 'weft-dot'), projectName = el('span');
  rowProject.value.append(projectDot, projectName);
  rowDate.value.classList.add('weft-mono');
  tip.append(tipStatus, tipTitle, tipRows, tipSummary);
  host.append(canvas, header, tip);

  // ---- Shapes and paints that never change -----------------------------------------------------
  const SHAPE = new Path2D();              // the chamfered node, at its own origin
  SHAPE.moveTo(CHAMFER, 0); SHAPE.lineTo(NODE_W, 0); SHAPE.lineTo(NODE_W, NODE_H - CHAMFER); SHAPE.lineTo(NODE_W - CHAMFER, NODE_H);
  SHAPE.lineTo(0, NODE_H); SHAPE.lineTo(0, CHAMFER); SHAPE.closePath();
  const GLYPH_CELL = new Path2D();
  GLYPH_CELL.moveTo(CHAMFER, 0); GLYPH_CELL.lineTo(CELL, 0); GLYPH_CELL.lineTo(CELL, NODE_H); GLYPH_CELL.lineTo(0, NODE_H); GLYPH_CELL.lineTo(0, CHAMFER); GLYPH_CELL.closePath();
  const BODY = 'rgba(7,10,19,0.94)';
  const fill = {};
  for (const [state, upper, lower] of [['done', 0.26, 0.1], ['active', 0.28, 0.1], ['open', 0.09, 0.02], ['locked', 0.05, 0.02], ['idea', 0.1, 0.03]]) {
    fill[state] = ctx.createLinearGradient(0, 0, 0, NODE_H);
    fill[state].addColorStop(0, rgba(STATUS[state].color, upper)); fill[state].addColorStop(1, rgba(STATUS[state].color, lower));
  }
  const shade = ctx.createLinearGradient(0, 0, GUTTER + 36, 0);      // the glass behind the lane labels
  shade.addColorStop(0, 'rgba(8,12,22,0.94)'); shade.addColorStop(0.78, 'rgba(8,12,22,0.9)'); shade.addColorStop(1, 'rgba(8,12,22,0)');
  const track = 'letterSpacing' in ctx ? (px) => { ctx.letterSpacing = px + 'px'; } : () => {};
  const calm = !!window.matchMedia?.('(prefers-reduced-motion: reduce)').matches;

  // ---- State -----------------------------------------------------------------------------------
  let model = null, lay = null, recs = new Map(), nodes = [], threads = [], lanes = [], tiers = 0;
  let W = 0, H = 0, dpr = 1, rawDpr = 0, top = 52, stale = true;
  let opened = false, frame = 0, last = 0, born = -1e9, closing = 0;
  let hover = null, selected = null, drag = null, pointer = null, lit = null;
  let grid = null, gridSize = 0, veil = null, veilTop = -1, tagW = 0, tipSize = { w: 320, h: 160 }, tipAt = '';
  const view = { x: 0, y: 0, k: 1 }, goal = { x: 0, y: 0, k: 1 };
  const flashes = new Map(), fits = new Map();

  // Shorten text to a width with an ellipsis, by measurement.
  function fit(text, font, width, spacing = 0) {
    const key = font + '|' + spacing + '|' + width + '|' + text;
    if (fits.has(key)) return fits.get(key);
    ctx.font = font; track(spacing);
    let out = text;
    if (ctx.measureText(text).width > width) {
      let lo = 0, hi = text.length - 1;
      while (lo < hi) {
        const mid = (lo + hi + 1) >> 1;
        if (ctx.measureText(text.slice(0, mid).trimEnd() + '…').width <= width) lo = mid; else hi = mid - 1;
      }
      out = text.slice(0, lo).trimEnd() + '…';
    }
    track(0);
    fits.set(key, out);
    return out;
  }
  const widthOf = (text, font, spacing = 0) => { ctx.font = font; track(spacing); const w = ctx.measureText(text).width; track(0); return w; };

  // ---- Model -> render records ------------------------------------------------------------------
  function setModel(next) {
    const before = recs, now = performance.now();
    model = next || { projects: [], tasks: [], agents: [] };
    lay = layout(model);
    if (fits.size > 4000) fits.clear();
    const projects = new Map((model.projects || []).map((p) => [p.id, p]));
    const agents = new Map((model.agents || []).map((a) => [a.id, a]));
    const tasks = new Map();
    for (const t of model.tasks || []) if (t && t.id != null && !tasks.has(t.id)) tasks.set(t.id, t);

    recs = new Map(); nodes = []; tiers = 0;
    for (const [id, box] of lay.nodes) {
      const task = tasks.get(id), state = stateOf(task), old = before.get(id);
      const hand = agents.get(task.by)?.title || task.by || '', when = task.when || '';
      const whenW = when ? widthOf(when, FONT.date) + 7 : 0;
      const n = {
        id, task, state, color: STATUS[state].color, glyph: glyphOf(state), project: projects.get(task.project) || null,
        x: box.x, y: box.y, depth: box.depth, lane: box.lane, pre: [], post: [],
        title: fit(String(task.title || id), FONT.title, TEXT_W),
        when, whenW, hand, handFit: hand ? fit(hand, FONT.hand, TEXT_W - whenW) : '',
        a: old ? old.a : 1, glow: old ? old.glow : 0, on: true,
      };
      if (old && old.state !== state && opened) flashes.set(id, now);
      recs.set(id, n); nodes.push(n);
      tiers = Math.max(tiers, box.depth + 1);
    }

    threads = lay.edges.map((e, i) => {
      const a = recs.get(e.from), b = recs.get(e.to), path = new Path2D(), pts = [];
      let length = 0, x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity, px = e.segs[0][0], py = e.segs[0][1];
      a.post.push(b); b.pre.push(a);
      path.moveTo(px, py); pts.push(px, py, 0);
      for (const s of e.segs) {
        path.bezierCurveTo(s[2], s[3], s[4], s[5], s[6], s[7]);
        for (let j = 0; j < 8; j += 2) { x0 = Math.min(x0, s[j]); x1 = Math.max(x1, s[j]); y0 = Math.min(y0, s[j + 1]); y1 = Math.max(y1, s[j + 1]); }
        for (let step = 1; step <= 20; step++) {            // a polyline of the curve, for the beads
          const t = step / 20, u = 1 - t;
          const x = u * u * u * s[0] + 3 * u * u * t * s[2] + 3 * u * t * t * s[4] + t * t * t * s[6];
          const y = u * u * u * s[1] + 3 * u * u * t * s[3] + 3 * u * t * t * s[5] + t * t * t * s[7];
          length += Math.hypot(x - px, y - py); pts.push(x, y, length); px = x; py = y;
        }
      }
      const kind = b.state === 'done' ? 'done' : b.state === 'active' || b.state === 'open' ? 'live' : 'dim';
      return { a, b, path, pts, length, kind, flow: b.state === 'active', phase: (i * 37) % 97, x0, y0, x1, y1, alpha: 1, glow: 0, on: false };
    });

    tagW = widthOf('SEALED', FONT.tag, 1.2) + 9;
    lanes = lay.lanes.map((l, i) => {
      const project = projects.get(l.project), sealed = l.layer === 'sealed', count = l.done + '/' + l.total;
      const name = String(project?.title || l.project || 'Unfiled').toUpperCase(), countW = widthOf(count, FONT.count);
      return {
        ...l, index: i, sealed, count, countW, color: project?.color || C.steel, a: 1, on: true,
        fitTall: fit(name, FONT.lane, GUTTER - 22 - 18, 1),
        fitShort: fit(name, FONT.lane, GUTTER - 22 - 14 - countW - 8 - (sealed ? tagW + 7 : 0), 1),
        first: sealed && (i === 0 || lay.lanes[i - 1].layer !== 'sealed'),
      };
    });

    const sum = { done: 0, active: 0, open: 0, locked: 0, idea: 0 };
    for (const n of nodes) sum[n.state]++;
    for (const state of STATES) tally[state].textContent = String(sum[state]);

    hover = hover && recs.get(hover.id) || null;
    relight();
    if (hover) fillTip(hover);
  }

  // The hovered task's whole chain: everything it rests on and everything that rests on it.
  function relight() {
    if (!hover) { lit = null; return; }
    const up = new Set([hover]), down = new Set([hover]);
    const walk = (seen, side) => { for (const n of seen) for (const m of n[side]) seen.add(m); };   // a Set visits what is added while it iterates
    walk(up, 'pre'); walk(down, 'post');
    const inLane = new Set();
    for (const n of up) inLane.add(n.lane);
    for (const n of down) inLane.add(n.lane);
    lit = { up, down, lanes: inLane };
  }

  function setHover(n) {
    if (n === hover) return;
    hover = n;
    relight();
    canvas.classList.toggle('weft-pointing', !!n);
    if (n) fillTip(n);
  }

  function fillTip(n) {
    const t = n.task, put = (row, text, optional) => {
      row.value.textContent = text || '—';
      row.key.style.display = row.value.style.display = optional && !text ? 'none' : '';
    };
    tipGlyph.textContent = n.glyph; tipLabel.textContent = STATUS[n.state].label; tipStatus.style.color = n.color;
    tipSeal.style.display = t.layer === 'sealed' ? '' : 'none';
    tipTitle.textContent = String(t.title || t.id);
    projectDot.style.background = n.project?.color || C.steel; projectName.textContent = n.project?.title || t.project || '—';
    put(rowDate, t.when); put(rowHand, n.hand); put(rowSource, t.source, true);
    put(rowWait, n.pre.filter((p) => p.state !== 'done').map((p) => p.task.title || p.id).join(' · '), true);
    tipSummary.textContent = t.summary || ''; tipSummary.style.display = t.summary ? '' : 'none';
    tipSize = { w: tip.offsetWidth || 320, h: tip.offsetHeight || 160 };
  }

  function placeTip() {
    if (!hover || drag) { if (tipAt) { tip.classList.remove('weft-tip-on'); tipAt = ''; } return; }
    const k = view.k, left = view.x + hover.x * k, up = view.y + hover.y * k, w = NODE_W * k, h = NODE_H * k;
    let x = clamp(left, Math.min(GUTTER + 8, W - tipSize.w - 12), Math.max(8, W - tipSize.w - 12)), y = up + h + 12;
    if (y + tipSize.h > H - 12) y = up - tipSize.h - 12;
    if (y < top + 8) {                     // no room above or below: stand beside the node
      y = clamp(up, top + 8, Math.max(top + 8, H - tipSize.h - 12));
      x = left + w + 12;
      if (x + tipSize.w > W - 12) x = Math.max(8, left - tipSize.w - 12);
    }
    const at = `translate(${Math.round(x)}px, ${Math.round(y)}px)`;
    if (at !== tipAt) { tip.style.transform = at; tipAt = at; tip.classList.add('weft-tip-on'); }
  }

  // ---- View ------------------------------------------------------------------------------------
  function measure() {
    rawDpr = window.devicePixelRatio || 1;
    dpr = Math.min(rawDpr, 3);
    W = host.clientWidth || window.innerWidth || 1280;
    H = host.clientHeight || window.innerHeight || 800;
    top = header.offsetHeight || 52;
    const w = Math.max(1, Math.round(W * dpr)), h = Math.max(1, Math.round(H * dpr));
    if (canvas.width !== w || canvas.height !== h) { canvas.width = w; canvas.height = h; }
    const step = Math.round(28 * dpr);      // the dot grid, one tile of sixteen dots with one brighter
    if (gridSize !== step * 4) {
      gridSize = step * 4;
      const tile = document.createElement('canvas');
      tile.width = tile.height = gridSize;
      const g = tile.getContext('2d');
      for (let i = 0; i < 4; i++) for (let j = 0; j < 4; j++) {
        const bright = i === 0 && j === 0;
        g.fillStyle = rgba(bright ? C.cyan : C.dim, bright ? 0.36 : 0.2);
        g.beginPath(); g.arc((i + 0.5) * step, (j + 0.5) * step, (bright ? 1.2 : 0.85) * dpr, 0, TAU); g.fill();
      }
      grid = ctx.createPattern(tile, 'repeat');
    }
    if (veilTop !== top) {                  // the fade under the header that the tier marks sit on
      veilTop = top;
      veil = ctx.createLinearGradient(0, top, 0, top + RULER + 12);
      veil.addColorStop(0, 'rgba(5,6,13,0.9)'); veil.addColorStop(0.6, 'rgba(5,6,13,0.6)'); veil.addColorStop(1, 'rgba(5,6,13,0)');
    }
    stale = false;
    if (lay) bound(goal);
  }

  // Keep the tree on screen: it may slide until an edge of it is EDGE px inside the frame.
  function bound(v) {
    const ax = GUTTER + EDGE, bx = W - EDGE - lay.width * v.k, ay = top + RULER + EDGE, by = H - EDGE - lay.height * v.k;
    v.x = clamp(v.x, Math.min(ax, bx), Math.max(ax, bx));
    v.y = clamp(v.y, Math.min(ay, by), Math.max(ay, by));
  }

  function centre(list, zoom) {
    let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
    for (const n of list) { x0 = Math.min(x0, n.x); y0 = Math.min(y0, n.y); x1 = Math.max(x1, n.x + NODE_W); y1 = Math.max(y1, n.y + NODE_H); }
    if (!list.length) { x0 = 0; y0 = 0; x1 = Math.min(lay.width, (W - GUTTER) / zoom); y1 = Math.min(lay.height, (H - top) / zoom); }
    const roomW = W - GUTTER - 120, roomH = H - top - RULER - 120;
    goal.k = clamp(Math.min(zoom, roomW / (x1 - x0), roomH / (y1 - y0)), ZOOM_MIN, ZOOM_MAX);
    goal.x = GUTTER + (W - GUTTER) / 2 - (x0 + x1) / 2 * goal.k;
    goal.y = top + RULER + (H - top - RULER) / 2 - (y0 + y1) / 2 * goal.k;
    bound(goal);
  }

  // What to look at on opening: the selected task, else the work in progress, else the latest dated task.
  function subject() {
    if (selected != null && recs.has(selected)) return [recs.get(selected)];
    const active = nodes.filter((n) => n.state === 'active');
    if (active.length) return active;
    let latest = null;
    for (const n of nodes) if (n.when && (!latest || n.when > latest.when)) latest = n;
    return latest ? [latest] : nodes.slice(0, 1);
  }

  const local = (e) => { const r = canvas.getBoundingClientRect(); return { x: e.clientX - r.left, y: e.clientY - r.top }; };
  function pick(p) {
    if (!p || p.x < GUTTER - 12 || p.y < top) return null;         // the label column and the header cover what is under them
    const x = (p.x - view.x) / view.k, y = (p.y - view.y) / view.k;
    for (const n of nodes) if (x >= n.x && x <= n.x + NODE_W && y >= n.y && y <= n.y + NODE_H) return n;
    return null;
  }

  // ---- Input -----------------------------------------------------------------------------------
  canvas.addEventListener('pointerdown', (e) => {
    if (e.button !== 0 || drag) return;
    const p = local(e);
    drag = { id: e.pointerId, x: p.x, y: p.y, x0: p.x, y0: p.y, vx: 0, vy: 0, at: e.timeStamp, moved: false };
    try { canvas.setPointerCapture(e.pointerId); } catch { /* a synthetic pointer has nothing to capture */ }
    Object.assign(goal, view);             // a grab stops any glide
  });
  canvas.addEventListener('pointermove', (e) => {
    const p = local(e);
    pointer = p;
    if (!drag || e.pointerId !== drag.id) return;
    const dx = p.x - drag.x, dy = p.y - drag.y, dt = Math.max(1, e.timeStamp - drag.at);
    drag.x = p.x; drag.y = p.y; drag.at = e.timeStamp;
    if (!drag.moved && Math.hypot(p.x - drag.x0, p.y - drag.y0) > 4) { drag.moved = true; canvas.classList.add('weft-grabbing'); setHover(null); }
    if (!drag.moved) return;
    goal.x += dx; goal.y += dy; bound(goal);
    view.x = goal.x; view.y = goal.y;      // the tree stays under the hand
    drag.vx = drag.vx * 0.6 + dx / dt * 0.4; drag.vy = drag.vy * 0.6 + dy / dt * 0.4;
  });
  const release = (e) => {
    if (!drag || e.pointerId !== drag.id) return;
    const d = drag;
    drag = null;
    canvas.classList.remove('weft-grabbing');
    try { canvas.releasePointerCapture(e.pointerId); } catch { /* already released */ }
    if (e.type === 'pointercancel') return;
    if (!d.moved) {
      const n = pick(local(e));
      if (n) { selected = n.id; onSelect?.(n.id); }
    } else if (!calm && e.timeStamp - d.at < 80) {                 // let a flick carry on
      goal.x += d.vx * 220; goal.y += d.vy * 220; bound(goal);
    }
  };
  canvas.addEventListener('pointerup', release);
  canvas.addEventListener('pointercancel', release);
  canvas.addEventListener('pointerleave', () => { pointer = null; if (!drag) setHover(null); });
  canvas.addEventListener('dblclick', (e) => { const n = pick(local(e)); if (n) onFocus?.(n.id); });
  canvas.addEventListener('wheel', (e) => {
    e.preventDefault();
    if (!lay) return;
    const p = local(e), unit = e.deltaMode === 1 ? 16 : e.deltaMode === 2 ? H : 1;
    const k = clamp(goal.k * Math.exp(-clamp(e.deltaY * unit, -300, 300) * (e.ctrlKey ? 0.01 : 0.0016)), ZOOM_MIN, ZOOM_MAX);
    const x = (p.x - goal.x) / goal.k, y = (p.y - goal.y) / goal.k;   // the world point under the cursor stays put
    goal.k = k; goal.x = p.x - x * k; goal.y = p.y - y * k;
    bound(goal);
  }, { passive: false });
  closeButton.addEventListener('click', () => shut('button'));
  // The overlay is modal: what happens on it stays on it.
  for (const type of ['wheel', 'pointerdown', 'mousedown', 'click', 'dblclick', 'contextmenu']) host.addEventListener(type, (e) => e.stopPropagation());
  const onKey = (e) => { if (e.key === 'Escape') { e.preventDefault(); e.stopPropagation(); shut('escape'); } };
  const onResize = () => { stale = true; };

  // ---- Frame -----------------------------------------------------------------------------------
  function tick(now) {
    frame = requestAnimationFrame(tick);
    const dt = clamp(now - last, 1, 64);
    last = now;
    if (stale || (window.devicePixelRatio || 1) !== rawDpr) measure();

    const pan = calm ? 1 : 1 - Math.exp(-dt / 75);
    if (!drag) {
      // One factor for all three keeps the point under the cursor fixed while a zoom settles.
      view.k += (goal.k - view.k) * pan; view.x += (goal.x - view.x) * pan; view.y += (goal.y - view.y) * pan;
      if (Math.abs(goal.k - view.k) < 1e-4 && Math.abs(goal.x - view.x) < 0.05 && Math.abs(goal.y - view.y) < 0.05) Object.assign(view, goal);
      if (pointer) setHover(pick(pointer));
    }
    const fade = calm ? 1 : 1 - Math.exp(-dt / 90);
    for (const n of nodes) {
      n.on = !lit || lit.up.has(n) || lit.down.has(n);
      n.a += ((n.on ? 1 : 0.25) - n.a) * fade;
      n.glow += ((lit && n.on ? (n === hover ? 1 : 0.5) : 0) - n.glow) * fade;
    }
    for (const t of threads) {
      t.on = !!lit && ((lit.up.has(t.a) && lit.up.has(t.b)) || (lit.down.has(t.a) && lit.down.has(t.b)));
      t.alpha += ((!lit || t.on ? 1 : 0.25) - t.alpha) * fade;
      t.glow += ((t.on ? 1 : 0) - t.glow) * fade;
    }
    for (const l of lanes) { l.on = !lit || lit.lanes.has(l.index); l.a += ((l.on ? 1 : 0.38) - l.a) * fade; }

    draw(now);
    placeTip();
  }

  function draw(now) {
    const k = view.k, s = dpr * k, ox = dpr * view.x, oy = dpr * view.y, age = now - born;
    const x0 = -view.x / k, y0 = -view.y / k, x1 = (W - view.x) / k, y1 = (H - view.y) / k;      // the world in view

    ctx.setTransform(1, 0, 0, 1, 0, 0);
    ctx.globalAlpha = 1;
    ctx.clearRect(0, 0, canvas.width, canvas.height);

    // Dot grid: drifts on its own and slides at less than the tree's pace, so it sits behind.
    if (grid) {
      const drift = calm ? 0 : now / 1000;
      const gx = ((view.x * 0.4 + drift * 5) * dpr) % gridSize, gy = ((view.y * 0.4 + drift * 3) * dpr) % gridSize;
      ctx.setTransform(1, 0, 0, 1, gx, gy);
      ctx.fillStyle = grid;
      ctx.fillRect(-gx, -gy, canvas.width, canvas.height);
    }

    // Lane bands and separators, in screen space.
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    lanes.forEach((l, i) => {
      const y = view.y + l.y * k, h = l.h * k;
      if (y + h < top || y > H) return;
      if (l.sealed) { ctx.fillStyle = rgba(C.violet, 0.065); ctx.fillRect(0, y, W, h); }
      else if (i % 2) { ctx.fillStyle = rgba(C.text, 0.014); ctx.fillRect(0, y, W, h); }
      ctx.fillStyle = l.first ? rgba(C.violet, 0.5) : rgba(C.line, 0.9);
      ctx.fillRect(0, Math.round(y), W, 1);
      if (i === lanes.length - 1) { ctx.fillStyle = rgba(l.sealed ? C.violet : C.line, l.sealed ? 0.3 : 0.9); ctx.fillRect(0, Math.round(y + h), W, 1); }
    });

    // Threads, the lit chain last so it lies on top.
    ctx.setTransform(s, 0, 0, s, ox, oy);
    ctx.lineCap = 'round'; ctx.lineJoin = 'miter';
    for (const pass of [false, true]) {
      for (const t of threads) {
        if (t.on !== pass || t.x1 < x0 || t.x0 > x1 || t.y1 < y0 || t.y0 > y1) continue;
        const shownPart = clamp((age - t.a.depth * STAGGER - 140) / 420, 0, 1);
        if (shownPart <= 0) continue;
        const style = THREAD[t.kind], width = Math.max(style.width + 0.7 * t.glow, 1 / k);
        const alpha = t.alpha * (style.alpha + (1 - style.alpha) * t.glow) * (style.dash ? shownPart : 1);
        const dash = style.dash || (shownPart < 1 ? [t.length * ease(shownPart), t.length + 12] : NONE);
        ctx.strokeStyle = t.kind === 'dim' && t.glow > 0.5 ? C.steel : style.color;
        ctx.setLineDash(dash);
        if (style.halo) { ctx.globalAlpha = alpha * (style.halo + 0.2 * t.glow); ctx.lineWidth = width + 4.5; ctx.stroke(t.path); }
        ctx.globalAlpha = alpha; ctx.lineWidth = width; ctx.stroke(t.path);
        if (shownPart >= 1) {                // a small head where the thread lands
          const tx = t.b.x - 0.5, ty = t.b.y + NODE_H / 2;
          ctx.fillStyle = ctx.strokeStyle;
          ctx.beginPath(); ctx.moveTo(tx, ty); ctx.lineTo(tx - 6, ty - 3); ctx.lineTo(tx - 6, ty + 3); ctx.closePath(); ctx.fill();
        }
      }
    }
    ctx.setLineDash(NONE);

    // Beads along the threads that feed work in progress.
    const bead = Math.max(1, 0.7 / k);
    for (const t of threads) {
      if (!t.flow || t.length < 1 || age < t.a.depth * STAGGER + 560 || t.x1 < x0 || t.x0 > x1 || t.y1 < y0 || t.y0 > y1) continue;
      const count = Math.max(1, Math.round(t.length / 90)), gap = t.length / count;
      for (let i = 0; i < count; i++) {
        const head = (now * 0.065 + i * gap + t.phase) % t.length;
        for (let j = 3; j >= 0; j--) {       // three fading dots trail each bead
          const d = head - j * 5 * bead;
          if (d < 0) continue;
          let q = 3;
          while (q < t.pts.length - 3 && t.pts[q + 2] < d) q += 3;
          const span = t.pts[q + 2] - t.pts[q - 1] || 1, f = (d - t.pts[q - 1]) / span;
          const x = t.pts[q - 3] + (t.pts[q] - t.pts[q - 3]) * f, y = t.pts[q - 2] + (t.pts[q + 1] - t.pts[q - 2]) * f;
          if (!j) { ctx.globalAlpha = t.alpha * 0.22; ctx.fillStyle = C.cyan; ctx.beginPath(); ctx.arc(x, y, 5.2 * bead, 0, TAU); ctx.fill(); }
          ctx.globalAlpha = t.alpha * (j ? 0.42 - j * 0.1 : 1);
          ctx.fillStyle = j ? C.cyan : C.white;
          ctx.beginPath(); ctx.arc(x, y, (j ? 1.7 - j * 0.3 : 2.1) * bead, 0, TAU); ctx.fill();
        }
      }
    }

    // Nodes: the quiet ones first, then those that glow, so no glow is painted over.
    const titleA = clamp((k - 0.4) / 0.12, 0, 1), metaA = clamp((k - 0.55) / 0.15, 0, 1);
    for (const pass of [false, true]) {
      for (const n of nodes) {
        const glows = n.state === 'active' || n.glow > 0.02;
        if (glows !== pass || n.x + NODE_W + 30 < x0 || n.x - 30 > x1 || n.y + NODE_H + 30 < y0 || n.y - 30 > y1) continue;
        const part = clamp((age - n.depth * STAGGER) / 280, 0, 1);
        if (part <= 0) continue;
        drawNode(n, s, ox, oy, now, ease(part), titleA, metaA);
      }
    }

    // A ring where a task has just changed state.
    for (const [id, since] of flashes) {
      const p = (now - since) / 900, n = recs.get(id);
      if (p >= 1 || !n) { flashes.delete(id); continue; }
      const f = 1 + 0.3 * ease(p);
      ctx.setTransform(s * f, 0, 0, s * f, ox + (n.x + NODE_W / 2 * (1 - f)) * s, oy + (n.y + NODE_H / 2 * (1 - f)) * s);
      ctx.globalAlpha = (1 - p) * 0.9; ctx.strokeStyle = n.color; ctx.lineWidth = 2 / f;
      ctx.stroke(SHAPE);
    }

    // The selection: four bright brackets that stay.
    const chosen = selected != null && recs.get(selected);
    if (chosen) {
      const o = 5.5 + (calm ? 0 : Math.sin(now / 600)), L = 11, ax = -o, ay = -o, bx = NODE_W + o, by = NODE_H + o;
      ctx.setTransform(s, 0, 0, s, ox + chosen.x * s, oy + chosen.y * s);
      ctx.globalAlpha = 1; ctx.strokeStyle = C.white; ctx.lineWidth = Math.max(1.8, 1.5 / k); ctx.lineCap = 'butt';
      ctx.shadowColor = rgba(C.cyan, 0.85); ctx.shadowBlur = 9 * s;
      ctx.beginPath();
      ctx.moveTo(ax, ay + L); ctx.lineTo(ax, ay); ctx.lineTo(ax + L, ay);
      ctx.moveTo(bx - L, ay); ctx.lineTo(bx, ay); ctx.lineTo(bx, ay + L);
      ctx.moveTo(bx, by - L); ctx.lineTo(bx, by); ctx.lineTo(bx - L, by);
      ctx.moveTo(ax + L, by); ctx.lineTo(ax, by); ctx.lineTo(ax, by - L);
      ctx.stroke();
      ctx.shadowColor = 'transparent'; ctx.shadowBlur = 0;
    }

    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.globalAlpha = 1;
    drawLabels();
    drawRuler();
  }

  function drawNode(n, s, ox, oy, now, part, titleA, metaA) {
    const state = n.state, color = n.color, hot = n === hover, lift = state === 'done' || state === 'active';
    const alpha = n.a * part * (state === 'locked' ? 0.55 + 0.4 * n.glow : 1);
    ctx.setTransform(s, 0, 0, s, ox + (n.x - (1 - part) * 16) * s, oy + n.y * s);
    ctx.globalAlpha = alpha;

    if (state === 'active') {
      const pulse = calm ? 0.5 : 0.5 + 0.5 * Math.sin(now / 480);
      ctx.shadowColor = rgba(color, 0.5 + 0.3 * pulse); ctx.shadowBlur = (10 + 12 * pulse) * s;
    } else if (n.glow > 0.02) { ctx.shadowColor = rgba(color, 0.55 * n.glow); ctx.shadowBlur = 14 * n.glow * s; }
    ctx.fillStyle = BODY; ctx.fill(SHAPE);
    ctx.shadowColor = 'transparent'; ctx.shadowBlur = 0;
    ctx.fillStyle = fill[state]; ctx.fill(SHAPE);
    ctx.fillStyle = rgba(color, lift ? 0.16 : 0.07); ctx.fill(GLYPH_CELL);
    if (lift) { ctx.fillStyle = rgba(C.white, 0.2); ctx.fillRect(CHAMFER + 1, 1, NODE_W - CHAMFER - 2, 1); }      // lit along the top edge

    ctx.strokeStyle = hot ? C.white : color;
    ctx.lineWidth = Math.max(hot ? 1.7 : 1.25, 1 / view.k);
    ctx.setLineDash(state === 'idea' ? [5, 4] : NONE);
    ctx.stroke(SHAPE);
    ctx.setLineDash(NONE);
    ctx.globalAlpha = alpha * 0.32; ctx.fillStyle = color; ctx.fillRect(CELL, 5, 1, NODE_H - 10);

    ctx.globalAlpha = alpha; ctx.textBaseline = 'middle'; ctx.textAlign = 'center';
    ctx.font = FONT.glyph; ctx.fillText(n.glyph, CELL / 2 + 1, NODE_H / 2 + 0.5);
    ctx.textAlign = 'left';
    if (titleA > 0) {
      ctx.globalAlpha = alpha * titleA; ctx.font = FONT.title; ctx.fillStyle = hot || state === 'active' ? C.white : C.text;
      ctx.fillText(n.title, TEXT_X, 15.5);
    }
    if (metaA > 0) {
      ctx.globalAlpha = alpha * metaA;
      if (n.when) { ctx.font = FONT.date; ctx.fillStyle = C.dim; ctx.fillText(n.when, TEXT_X, 31); }
      if (n.handFit) { ctx.font = FONT.hand; ctx.fillStyle = C.steel; ctx.fillText(n.handFit, TEXT_X + n.whenW, 30.5); }
      if (!n.when && !n.handFit) {           // nothing dated, no hand: say the state in words
        ctx.font = FONT.state; ctx.fillStyle = C.dim; track(1.1);
        ctx.fillText(STATUS[state].label.toUpperCase(), TEXT_X, 31);
        track(0);
      }
    }
  }

  // Sticky lane labels down the left edge: the project in its colour, done over total, a SEALED tag.
  function drawLabels() {
    ctx.save();
    ctx.beginPath(); ctx.rect(0, top, W, H - top); ctx.clip();
    ctx.fillStyle = shade; ctx.fillRect(0, top, GUTTER + 36, H - top);
    ctx.textBaseline = 'middle'; ctx.lineWidth = 1;
    const k = view.k, floor = top + RULER + 2;
    const tag = (right, mid) => {
      ctx.strokeStyle = rgba(C.violet, 0.6); ctx.strokeRect(right - tagW + 0.5, mid - 5.5, tagW - 1, 12);
      ctx.font = FONT.tag; ctx.fillStyle = C.violet; ctx.textAlign = 'left'; track(1.2);
      ctx.fillText('SEALED', right - tagW + 5, mid + 0.5);
      track(0);
    };
    for (const l of lanes) {
      const y0 = view.y + l.y * k, h = l.h * k;
      if (y0 + h < top || y0 > H) continue;
      const tall = h >= 46, block = tall ? 30 : 14, complete = l.total > 0 && l.done === l.total;
      const y = Math.min(Math.max(tall ? y0 + 9 : y0 + (h - block) / 2, floor), y0 + h - block - 4);
      ctx.globalAlpha = l.a;
      ctx.fillStyle = l.color; ctx.fillRect(12, y, 2, block);
      ctx.textAlign = 'left'; ctx.font = FONT.lane; track(1);
      ctx.fillText(tall ? l.fitTall : l.fitShort, 22, y + 7.5);
      track(0);
      ctx.font = FONT.count; ctx.fillStyle = complete ? C.jade : C.steel;
      if (tall) {
        ctx.fillText(l.count, 22, y + 23.5);
        const bar = 22 + l.countW + 8;      // a hairline of progress
        ctx.fillStyle = rgba(C.steel, 0.28); ctx.fillRect(bar, y + 22.5, 52, 2);
        if (l.total) { ctx.fillStyle = C.jade; ctx.fillRect(bar, y + 22.5, 52 * l.done / l.total, 2); }
        if (l.sealed) tag(GUTTER - 14, y + 23);
      } else {
        ctx.textAlign = 'right'; ctx.fillText(l.count, GUTTER - 14, y + 7.5);
        if (l.sealed) tag(GUTTER - 14 - l.countW - 7, y + 7);
      }
    }
    ctx.restore();
    ctx.globalAlpha = 1;
  }

  // Tier marks under the header, one over each column.
  function drawRuler() {
    ctx.fillStyle = veil; ctx.fillRect(0, top, W, RULER + 12);
    ctx.font = FONT.tier; ctx.textAlign = 'center'; ctx.textBaseline = 'middle'; track(1.4);
    for (let d = 0; d < tiers; d++) {
      const x = view.x + (PAD_L + d * PITCH_X + NODE_W / 2) * view.k;
      if (x < GUTTER + 30 || x > W + 60) continue;
      ctx.globalAlpha = 0.85; ctx.fillStyle = C.dim; ctx.fillText('TIER ' + roman(d + 1), x, top + 11.5);
      ctx.globalAlpha = 0.5; ctx.fillRect(Math.round(x), top + 19, 1, 4);
    }
    track(0);
    ctx.globalAlpha = 1;
  }

  // ---- Open and close --------------------------------------------------------------------------
  function shut(reason) {
    if (!opened) return;
    opened = false;
    cancelAnimationFrame(frame);
    window.removeEventListener('keydown', onKey, true);
    window.removeEventListener('resize', onResize);
    drag = null; pointer = null;
    setHover(null); placeTip();
    canvas.classList.remove('weft-grabbing');
    host.classList.remove('weft-open'); host.classList.add('weft-closing');     // a short fade, then gone
    closing = setTimeout(() => host.classList.remove('weft-closing'), 200);
    host.dispatchEvent(new CustomEvent('weft:close', { detail: { reason } }));
  }

  return {
    // Show the tree, centred on the selected task, else on the work in progress, else on the latest work.
    open(next, selectedTaskId) {
      if (next || !lay) setModel(next);
      clearTimeout(closing);
      host.classList.remove('weft-closing'); host.classList.add('weft-open');
      const fresh = !opened;
      opened = true;
      measure();
      selected = selectedTaskId != null && recs.has(selectedTaskId) ? selectedTaskId : null;
      centre(subject(), clamp((W - GUTTER) / 1400, 0.7, 1));
      if (!fresh) return;
      if (calm) { Object.assign(view, goal); born = -1e9; }
      else {                                // arrive from slightly further out, and weave in column by column
        const cx = GUTTER + (W - GUTTER) / 2, cy = top + (H - top) / 2, k = goal.k * 0.94;
        view.k = k; view.x = cx - (cx - goal.x) / goal.k * k; view.y = cy - (cy - goal.y) / goal.k * k;
        born = performance.now();
      }
      last = performance.now();
      window.addEventListener('keydown', onKey, true);
      window.addEventListener('resize', onResize);
      frame = requestAnimationFrame(tick);
    },
    // New data, open or closed. Pan, zoom and selection stay.
    update(next) {
      setModel(next);
      if (opened) bound(goal);
    },
    close() { shut('api'); },
    get isOpen() { return opened; },
  };
}

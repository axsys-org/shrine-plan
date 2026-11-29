// The data layer: read the harness out of a Shrine world over MCP, or fall back to the bundled snapshot.
import { FORM_COLOR } from './palette.js';

export const NODE = '/0x11';
export const BASE = NODE + '/user/harness';
const WHO = 'commander';
let seq = 0;

async function tool(name, args) {
  const response = await fetch('/mcp', {
    method: 'POST', headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ jsonrpc: '2.0', id: ++seq, method: 'tools/call', params: { name: 'mcp/' + name, arguments: args } }),
  });
  const reply = await response.json();
  if (reply.error) throw new Error(reply.error.message || JSON.stringify(reply.error));
  if (reply.result.isError) throw new Error(reply.result.content?.[0]?.text || 'refused');
  return reply.result.structuredContent;
}

const slots = (node) => Object.fromEntries(Object.entries(node.properties || {}).map(([k, v]) => [k.replace(/^\//, ''), v]));
const leaf = (path) => path.slice(path.lastIndexOf('/') + 1);
const words = (text) => (text || '').split(/\s+/).filter(Boolean);
const plot = (text) => { const [x, z] = (text || '0,0').split(',').map(Number); return { x: x || 0, z: z || 0 }; };

function child(node, name) { return (node?.children || []).find((c) => leaf(c.path) === name); }

// Build the model the map draws from two trees: /user/harness at z and /agent at y.
function fromTrees(harness, agents) {
  const model = blank();
  model.harness = { title: 'Precinct', owner: '', node: '0x11', ...slots(harness) };
  for (const s of child(harness, 'sectors')?.children || []) model.sectors.push({ id: leaf(s.path), ...slots(s), ...plot(slots(s).plot) });
  for (const layer of ['open', 'sealed']) {
    const root = child(harness, layer);
    for (const p of child(root, 'projects')?.children || []) model.projects.push({ id: leaf(p.path), layer, path: p.path, ...slots(p), ...plot(slots(p).plot) });
    for (const t of child(root, 'tasks')?.children || []) {
      const s = slots(t);
      model.tasks.push({ id: leaf(t.path), layer, path: t.path, title: s.title || leaf(t.path), project: s.project, status: s.status || 'open',
        when: s.when || '', by: s.by || '', after: words(s.after), source: s.source || '', summary: s.summary || '' });
    }
    for (const k of child(root, 'skills')?.children || []) model.skills.push({ id: leaf(k.path), layer, path: k.path, ...slots(k), serves: words(slots(k).serves) });
    for (const m of child(root, 'memories')?.children || []) model.memories.push({ id: leaf(m.path), layer, path: m.path, ...slots(m) });
    if (layer === 'open') for (const o of child(root, 'outposts')?.children || []) model.outposts.push({ id: leaf(o.path), ...slots(o), ...plot(slots(o).plot) });
  }
  for (const a of agents?.children || []) {
    const s = slots(a);
    if (s.station || s.model || s.family) model.agents.push({ id: leaf(a.path), path: a.path, title: leaf(a.path), family: 'visitor', status: 'dormant', ...s });
  }
  return finish(model);
}

function fromSnapshot(base) {
  const model = blank();
  model.harness = base.harness;
  model.sectors = base.sectors.map((s) => ({ ...s, ...plot(s.plot) }));
  model.projects = base.projects.map((p) => ({ ...p, path: `${BASE}/${p.layer}/projects/${p.id}`, ...plot(p.plot) }));
  model.tasks = base.tasks.map((t) => ({ ...t, path: `${BASE}/${t.layer}/tasks/${t.id}`, after: words(t.after) }));
  model.skills = base.skills.map((k) => ({ ...k, path: `${BASE}/${k.layer}/skills/${k.id}`, serves: words(k.serves) }));
  model.memories = base.memories.map((m) => ({ ...m, path: `${BASE}/${m.layer}/memories/${m.id}` }));
  model.agents = base.agents.map((a) => ({ ...a, path: `${NODE}/agent/${a.id}` }));
  model.outposts = base.outposts.map((o) => ({ ...o, ...plot(o.plot) }));
  return finish(model);
}

function blank() {
  return { live: false, epoch: 0, harness: {}, sectors: [], projects: [], tasks: [], skills: [], memories: [], agents: [], outposts: [], counts: {} };
}

// Derived fields: colours, the locked flag, and the counts the top bar shows.
export function finish(model) {
  const tasks = new Map(model.tasks.map((t) => [t.id, t]));
  for (const p of model.projects) p.color = FORM_COLOR[p.form] || '#8fa3c8';
  for (const t of model.tasks) t.locked = t.status !== 'done' && t.after.some((id) => tasks.get(id) && tasks.get(id).status !== 'done');
  const tally = { done: 0, active: 0, open: 0, idea: 0, locked: 0 };
  for (const t of model.tasks) { tally[t.status] = (tally[t.status] || 0) + 1; if (t.locked && t.status !== 'active') tally.locked++; }
  model.counts = { tasks: tally, hands: model.agents.length, working: model.agents.filter((a) => a.status === 'working').length,
    memories: model.memories.length, skills: model.skills.length, sealed: model.tasks.filter((t) => t.layer === 'sealed').length };
  return model;
}

export async function load() {
  try {
    const reply = await tool('read', { reads: [{ path: BASE, care: 'z', limit: 500 }, { path: NODE + '/agent', care: 'y', limit: 200 }] });
    const [harness, agents] = reply.answers;
    if (harness.error || !harness.exists) throw new Error(harness.error || 'the world has no /user/harness: run seed.py');
    const model = fromTrees(harness, agents);
    model.live = true;
    const log = await tool('history', { limit: 1, who: 'all' });
    model.epoch = log.events?.[0]?.epoch || 0;
    return model;
  } catch (error) {
    const base = await (await fetch('/data/base.json')).json();
    const model = fromSnapshot(base);
    model.offline = String(error.message || error);
    return model;
  }
}

// Events since an epoch, oldest first: [{epoch, who, touched}].
export async function since(epoch) {
  const log = await tool('history', { after: epoch, limit: 100 });
  return log.events || [];
}

export async function write(records) {
  const reply = await tool('write', { records, who: WHO });
  if (reply.refused) throw new Error(typeof reply.refused === 'string' ? reply.refused : 'the world refused the write');
  return reply;
}

export const today = () => new Date().toISOString().slice(0, 10);
export const slug = (title) => (title.toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_+|_+$/g, '').replace(/^(\d)/, 't$1') || 'task').slice(0, 40);

// The project a touched path belongs to, so an event can be drawn where it landed.
export function owner(model, path) {
  const task = model.tasks.find((t) => t.path === path); if (task) return task.project;
  const project = model.projects.find((p) => path === p.path || path.startsWith(p.path + '/')); if (project) return project.id;
  const memory = model.memories.find((m) => m.path === path); if (memory) return memory.project;
  const agent = model.agents.find((a) => path === a.path || path.startsWith(a.path + '/')); if (agent) return agent.station;
  return path.startsWith(BASE) || path.startsWith(NODE + '/agent') ? 'harness' : null;
}

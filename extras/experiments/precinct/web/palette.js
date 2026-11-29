// Shared colours and status vocabulary for the map, the HUD and the weft.
export const C = {
  bg: '#05060d', ink: '#0a0d18', line: '#1c2740', text: '#d7e4ff', dim: '#7286ad',
  cyan: '#4fe3ff', jade: '#4dffb4', amber: '#ffb547', verm: '#ff5a36', violet: '#a98bff',
  rose: '#ff6fb5', gold: '#ffd27a', blue: '#6f9bff', white: '#e8f1ff', steel: '#8fa3c8',
};

// A task's display state. `locked` is derived: open or idea with an unfinished prerequisite.
export const STATUS = {
  done: { color: C.jade, label: 'Done', icon: '◆' },
  active: { color: C.amber, label: 'In progress', icon: '▶' },
  open: { color: C.cyan, label: 'Available', icon: '◇' },
  locked: { color: '#5b6b8c', label: 'Locked', icon: '▪' },
  idea: { color: C.violet, label: 'Idea', icon: '✦' },
};

export const FORM_COLOR = {
  sanctum: C.verm, loom: C.cyan, refinery: C.jade, biodome: C.jade, forge: C.amber, foundry: C.verm,
  spire: C.blue, reactor: C.blue, drill: C.amber, gate: C.white, dock: C.cyan, cradle: C.jade,
  archive: C.gold, carillon: C.rose, beacon: C.white, vault: C.violet, hangar: C.violet,
  workshop: C.violet, observatory: C.violet, outpost: C.steel,
};

export const FAMILY_COLOR = { claude: C.amber, gpt: C.cyan, human: C.white, visitor: C.rose };

// The state a task shows: its stored status, or locked while a prerequisite is unfinished.
export function shown(task) {
  return task.locked && task.status !== 'done' && task.status !== 'active' ? 'locked' : task.status;
}

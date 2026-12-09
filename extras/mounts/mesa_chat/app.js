'use strict';

const state = {
  data: null,
  epoch: '',
  selectedPeer: null,
  replyTo: null,
  addMode: 'direct',
  pollTimer: null,
  lastReadSent: {},
};

const $ = (id) => document.getElementById(id);

function shortId(id) {
  if (!id) return '0x…';
  return id.length > 16 ? `${id.slice(0, 10)}…${id.slice(-4)}` : id;
}

function peerDisplayName(p) {
  return (p.alias || p.remote_name || shortId(p.id)).trim();
}

function initials(label) {
  const clean = (label || '?').replace(/^0x/, '');
  return (clean[0] || '?').toUpperCase();
}

function fmtTime(ts) {
  if (!ts) return '';
  const d = new Date(ts * 1000);
  return d.toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
}

function fmtDate(ts) {
  if (!ts) return '';
  const d = new Date(ts * 1000);
  const today = new Date();
  if (d.toDateString() === today.toDateString()) return 'Today';
  return d.toLocaleDateString([], { month: 'short', day: 'numeric', year: 'numeric' });
}

let toastTimer = null;
function showToast(msg, isError = false) {
  const el = $('toast');
  el.textContent = msg;
  el.classList.toggle('error', isError);
  el.classList.remove('hidden');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.add('hidden'), 3200);
}

async function copyText(text, label = 'Copied') {
  try {
    await navigator.clipboard.writeText(text);
    showToast(label);
  } catch {
    const ta = document.createElement('textarea');
    ta.value = text;
    document.body.appendChild(ta);
    ta.select();
    document.execCommand('copy');
    ta.remove();
    showToast(label);
  }
}

async function apiGet(path) {
  const res = await fetch(path, { cache: 'no-store' });
  if (!res.ok) throw new Error(`HTTP ${res.status}`);
  return res.json();
}

async function apiPost(path, payload) {
  const res = await fetch(path, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(payload),
  });
  const body = await res.json().catch(() => ({ ok: false, error: `HTTP ${res.status}` }));
  if (!res.ok || body.ok === false) {
    throw new Error(body.error || `HTTP ${res.status}`);
  }
  return body;
}

function buildInviteObject(me) {
  const obj = {
    node: me.id,
    key: me.key_hex,
    host: me.host || window.location.hostname,
    port: me.port || 0,
    domain: me.domain || 'urbtc',
  };
  if (me.pass_hex) obj.pass = me.pass_hex;
  if (me.name) obj.name = me.name;
  return obj;
}

function renderSelf(me) {
  const label = me.name || shortId(me.id);
  $('me-name').textContent = label;
  $('me-avatar').textContent = initials(label);
  $('me-id-btn').textContent = shortId(me.id);
  $('me-id-btn').onclick = () => copyText(me.id, 'Copied your PeerId');

  const mesaBadge = $('mesa-badge');
  if (me.port > 0 && me.key_hex) {
    mesaBadge.textContent = `Mesa :${me.port}`;
    mesaBadge.className = 'badge badge-ok';
  } else {
    mesaBadge.textContent = 'Mesa offline';
    mesaBadge.className = 'badge badge-warn';
  }

  const btcBadge = $('btc-badge');
  if (me.managed) {
    btcBadge.classList.remove('hidden');
    if (me.ready) {
      btcBadge.textContent = `BTC #${me.btc_height.toLocaleString()}`;
      btcBadge.className = 'badge badge-ok';
    } else {
      btcBadge.textContent = me.btc_height ? `BTC syncing #${me.btc_height}` : 'BTC syncing…';
      btcBadge.className = 'badge badge-warn';
    }
  } else {
    btcBadge.classList.add('hidden');
  }
}

function renderKnocks(knocks) {
  const sec = $('knocks-section');
  const list = $('knocks-list');
  $('knocks-count').textContent = String(knocks.length);
  if (!knocks.length) {
    sec.classList.add('hidden');
    list.innerHTML = '';
    return;
  }
  sec.classList.remove('hidden');
  list.innerHTML = '';
  for (const k of knocks) {
    const card = document.createElement('div');
    card.className = 'knock-card';

    const idEl = document.createElement('div');
    idEl.className = 'knock-id mono';
    idEl.textContent = shortId(k.id);
    idEl.title = k.id;

    const metaEl = document.createElement('div');
    metaEl.className = 'knock-meta mono';
    metaEl.textContent = `${k.host}:${k.port} · life ${k.life}${k.pass_hex ? ' · pass' : ''}`;

    const btns = document.createElement('div');
    btns.className = 'knock-btns';

    const acceptBtn = document.createElement('button');
    acceptBtn.className = 'btn btn-primary btn-sm';
    acceptBtn.textContent = 'Accept';
    acceptBtn.onclick = async () => {
      acceptBtn.disabled = true;
      try {
        await apiPost('/mesa-chat/api/peer/accept-knock', { peer: k.id });
        showToast(`Accepted ${shortId(k.id)}`);
        state.selectedPeer = k.id;
        await pollNow(true);
      } catch (e) {
        showToast(e.message, true);
        acceptBtn.disabled = false;
      }
    };

    const dismissBtn = document.createElement('button');
    dismissBtn.className = 'btn btn-secondary btn-sm';
    dismissBtn.textContent = 'Dismiss';
    dismissBtn.onclick = async () => {
      dismissBtn.disabled = true;
      try {
        await apiPost('/mesa-chat/api/peer/dismiss-knock', { peer: k.id });
        showToast('Knock dismissed');
        await pollNow(true);
      } catch (e) {
        showToast(e.message, true);
        dismissBtn.disabled = false;
      }
    };

    btns.append(acceptBtn, dismissBtn);
    card.append(idEl, metaEl, btns);
    list.append(card);
  }
}

function peerDotClass(p) {
  if (p.withdrawn || p.barred) return 'dot-danger';
  if (p.head > 0 || p.msg_count > 0 || p.tip_height > 0) return 'dot-ok';
  return 'dot-warn';
}

function renderPeers(peers) {
  const list = $('peers-list');
  $('peers-count').textContent = String(peers.length);

  const sorted = [...peers].sort((a, b) => (b.last_ts - a.last_ts) || peerDisplayName(a).localeCompare(peerDisplayName(b)));
  let totalUnread = 0;
  for (const p of sorted) totalUnread += p.unread || 0;
  document.title = totalUnread > 0 ? `(${totalUnread}) Mesa Chat · Shrine` : 'Mesa Chat · Shrine';

  if (!sorted.length) {
    list.innerHTML = '<div class="peers-empty">No friends added yet.<br>Share your invite or click <strong>+ Add Friend</strong>.</div>';
    return;
  }

  list.innerHTML = '';
  for (const p of sorted) {
    const item = document.createElement('div');
    item.className = 'peer-item' + (state.selectedPeer === p.id ? ' active' : '');
    item.onclick = () => selectPeer(p.id);

    const av = document.createElement('div');
    av.className = 'avatar';
    const name = peerDisplayName(p);
    av.textContent = initials(name);

    const body = document.createElement('div');
    body.className = 'peer-item-body';

    const top = document.createElement('div');
    top.className = 'peer-item-top';

    const nameEl = document.createElement('span');
    nameEl.className = 'peer-item-name';
    const dot = document.createElement('span');
    dot.className = `dot ${peerDotClass(p)}`;
    nameEl.append(dot, document.createTextNode(name));

    const timeEl = document.createElement('span');
    timeEl.className = 'peer-item-time';
    timeEl.textContent = fmtTime(p.last_ts);
    top.append(nameEl, timeEl);

    const bot = document.createElement('div');
    bot.className = 'peer-item-bottom';

    const prev = document.createElement('span');
    prev.className = 'peer-item-preview';
    prev.textContent = p.last_preview || `${p.host}:${p.port}`;
    bot.append(prev);

    if (p.unread > 0 && state.selectedPeer !== p.id) {
      const u = document.createElement('span');
      u.className = 'unread-pill';
      u.textContent = String(p.unread);
      bot.append(u);
    }

    body.append(top, bot);
    item.append(av, body);
    list.append(item);
  }
}

function markPeerReadIfNeeded(peer, msgs) {
  if (!peer || !msgs.length) return;
  let maxIn = 0;
  for (const m of msgs) {
    if (!m.mine && m.ts > maxIn) maxIn = m.ts;
  }
  if (maxIn > (peer.last_read || 0) && (state.lastReadSent[peer.id] || 0) < maxIn) {
    state.lastReadSent[peer.id] = maxIn;
    apiPost('/mesa-chat/api/peer/meta', { peer: peer.id, last_read: maxIn }).catch(() => {});
  }
}

function renderThread() {
  const appEl = $('app');
  const emptyEl = $('empty-state');
  const viewEl = $('thread-view');
  const peers = state.data?.peers || [];
  const peer = peers.find((p) => p.id === state.selectedPeer);

  if (!peer) {
    appEl.classList.remove('has-selection');
    emptyEl.classList.remove('hidden');
    viewEl.classList.add('hidden');
    return;
  }

  appEl.classList.add('has-selection');
  emptyEl.classList.add('hidden');
  viewEl.classList.remove('hidden');

  const name = peerDisplayName(peer);
  $('peer-avatar').textContent = initials(name);
  $('peer-title').textContent = name;
  const subParts = [shortId(peer.id), `${peer.host}:${peer.port}`];
  if (peer.remote_bio) subParts.push(peer.remote_bio);
  $('peer-sub').textContent = subParts.join(' · ');

  const badge = $('peer-status-badge');
  const banner = $('peer-banner');
  if (peer.withdrawn) {
    badge.textContent = 'Withdrawn';
    badge.className = 'badge badge-danger';
    banner.textContent = `Peer withdrawn (${peer.cause || 'on-chain spend'}). Outgoing traffic is fenced.`;
    banner.classList.remove('hidden');
  } else if (peer.barred) {
    badge.textContent = 'Barred';
    badge.className = 'badge badge-danger';
    banner.textContent = `Peer barred by Mesa/Groundwire: ${peer.cause || 'rejected'}`;
    banner.classList.remove('hidden');
  } else if (peer.tip_height > 0) {
    badge.textContent = `Bitcoin #${peer.tip_height.toLocaleString()}`;
    badge.className = 'badge badge-ok';
    banner.classList.add('hidden');
  } else {
    badge.textContent = 'E2E Mesa UDP';
    badge.className = 'badge badge-ok';
    banner.classList.add('hidden');
  }

  const msgs = (state.data.messages && state.data.messages[peer.id]) || [];
  markPeerReadIfNeeded(peer, msgs);

  const scroll = $('messages-scroll');
  const wasNearBottom = scroll.scrollHeight - scroll.scrollTop - scroll.clientHeight < 80;
  const msgById = Object.fromEntries(msgs.map((m) => [m.id, m]));

  const list = $('messages-list');
  list.innerHTML = '';
  if (!msgs.length) {
    const empty = document.createElement('div');
    empty.className = 'msg-empty';
    empty.textContent = `No messages with ${name} yet. Send the first message over Mesa UDP!`;
    list.append(empty);
  } else {
    let lastDay = '';
    for (const m of msgs) {
      const day = fmtDate(m.ts);
      if (day && day !== lastDay) {
        const div = document.createElement('div');
        div.className = 'date-divider';
        div.textContent = day;
        list.append(div);
        lastDay = day;
      }

      const row = document.createElement('div');
      row.className = 'msg-row' + (m.mine ? ' mine' : '');

      const bubble = document.createElement('div');
      bubble.className = 'msg-bubble';

      if (m.reply) {
        const q = document.createElement('div');
        q.className = 'msg-reply-quote';
        const orig = msgById[m.reply];
        q.textContent = orig ? orig.body : `↩ ${m.reply}`;
        bubble.append(q);
      }

      const text = document.createElement('div');
      text.className = 'msg-text';
      text.textContent = m.body;

      const foot = document.createElement('div');
      foot.className = 'msg-foot';

      const repBtn = document.createElement('button');
      repBtn.className = 'msg-reply-btn';
      repBtn.type = 'button';
      repBtn.textContent = 'Reply';
      repBtn.onclick = () => setReply(m);

      const t = document.createElement('span');
      t.textContent = fmtTime(m.ts);

      foot.append(repBtn, t);
      bubble.append(text, foot);
      row.append(bubble);
      list.append(row);
    }
  }

  if (wasNearBottom) {
    scroll.scrollTop = scroll.scrollHeight;
  }
}

function setReply(msg) {
  state.replyTo = msg;
  if (!msg) {
    $('reply-bar').classList.add('hidden');
    $('reply-preview').textContent = '';
    return;
  }
  $('reply-bar').classList.remove('hidden');
  $('reply-preview').textContent = msg.body.slice(0, 120);
  $('composer-input').focus();
}

function selectPeer(peerId) {
  state.selectedPeer = peerId;
  setReply(null);
  renderPeers(state.data?.peers || []);
  renderThread();
  const scroll = $('messages-scroll');
  scroll.scrollTop = scroll.scrollHeight;
  $('composer-input').focus();
}

function renderAll() {
  if (!state.data) return;
  renderSelf(state.data.self);
  renderKnocks(state.data.knocks || []);
  renderPeers(state.data.peers || []);
  renderThread();
}

async function pollNow(force = false) {
  try {
    const data = await apiGet('/mesa-chat/api/state');
    const sig = JSON.stringify([data.epoch, data.self, data.peers, data.knocks, data.messages]);
    if (force || sig !== state.epoch) {
      state.epoch = sig;
      state.data = data;
      renderAll();
    }
  } catch (err) {
    const mb = $('mesa-badge');
    mb.textContent = 'Reconnecting…';
    mb.className = 'badge badge-warn';
  }
}

function schedulePoll() {
  clearTimeout(state.pollTimer);
  const interval = document.hidden ? 4000 : 1200;
  state.pollTimer = setTimeout(async () => {
    await pollNow(false);
    schedulePoll();
  }, interval);
}

function openModal(id) { $(id).classList.remove('hidden'); }
function closeModal(id) { $(id).classList.add('hidden'); }

function openInviteModal() {
  if (!state.data) return;
  const me = state.data.self;
  const inv = buildInviteObject(me);
  $('invite-json').value = JSON.stringify(inv, null, 2);

  const grid = $('invite-details');
  grid.innerHTML = '';
  const rows = [
    ['PeerId', me.id],
    ['Endpoint', me.port ? `${me.host || '(set --address)'}:${me.port}` : 'Not bound'],
    ['Domain', me.domain || 'urbtc'],
    ['Public Key', me.key_hex || '—'],
  ];
  if (me.pass_hex) rows.push(['Kelvin-8 Pass', `${me.pass_hex.slice(0, 32)}… (${me.pass_hex.length / 2} B)`]);
  for (const [k, v] of rows) {
    const dk = document.createElement('div'); dk.className = 'kv-k'; dk.textContent = k;
    const dv = document.createElement('div'); dv.className = 'kv-v mono'; dv.textContent = v;
    grid.append(dk, dv);
  }
  openModal('modal-invite');
}

function setAddMode(mode) {
  state.addMode = mode;
  $('tab-direct').classList.toggle('active', mode === 'direct');
  $('tab-gw').classList.toggle('active', mode === 'gw');
  $('direct-fields').classList.toggle('hidden', mode !== 'direct');
  $('gw-fields').classList.toggle('hidden', mode !== 'gw');
  $('btn-submit-add').textContent = mode === 'gw' ? 'Verify on Bitcoin' : 'Add Friend';
}

function openAddModal() {
  $('form-add-peer').reset();
  setAddMode(state.data?.self?.managed ? 'gw' : 'direct');
  openModal('modal-add');
  $('add-paste').focus();
}

function openProfileModal() {
  const me = state.data?.self || {};
  $('prof-name').value = me.name || '';
  $('prof-bio').value = me.bio || '';
  openModal('modal-profile');
  $('prof-name').focus();
}

function openPeerModal() {
  const peer = (state.data?.peers || []).find((p) => p.id === state.selectedPeer);
  if (!peer) return;
  $('peer-alias-input').value = peer.alias || '';
  const grid = $('peer-details-grid');
  grid.innerHTML = '';
  const rows = [
    ['PeerId', peer.id],
    ['Remote Name', peer.remote_name || '—'],
    ['Endpoint', `${peer.host}:${peer.port}`],
    ['Public Key', peer.key_hex || '—'],
    ['Life / Rift', `${peer.life} / ${peer.rift}`],
    ['Synced Head', String(peer.head || 0)],
    ['Status', peer.withdrawn ? `withdrawn (${peer.cause})` : (peer.barred ? `barred (${peer.cause})` : (peer.status || 'active'))],
  ];
  if (peer.tip_height) rows.push(['BTC Tip Height', String(peer.tip_height)]);
  for (const [k, v] of rows) {
    const dk = document.createElement('div'); dk.className = 'kv-k'; dk.textContent = k;
    const dv = document.createElement('div'); dv.className = 'kv-v mono'; dv.textContent = v;
    grid.append(dk, dv);
  }
  openModal('modal-peer');
}

function wireEvents() {
  document.querySelectorAll('.modal-close').forEach((btn) => {
    btn.addEventListener('click', () => closeModal(btn.dataset.close));
  });
  document.querySelectorAll('.modal-backdrop').forEach((bg) => {
    bg.addEventListener('click', (e) => { if (e.target === bg) bg.classList.add('hidden'); });
  });

  $('btn-invite').onclick = openInviteModal;
  $('empty-invite').onclick = openInviteModal;
  $('btn-copy-invite').onclick = () => copyText($('invite-json').value, 'Copied invite JSON');

  $('btn-add-peer').onclick = openAddModal;
  $('empty-add').onclick = openAddModal;
  $('tab-direct').onclick = () => setAddMode('direct');
  $('tab-gw').onclick = () => setAddMode('gw');

  $('add-paste').addEventListener('input', (e) => {
    const raw = e.target.value.trim();
    if (!raw.startsWith('{')) return;
    try {
      const obj = JSON.parse(raw);
      if (obj.node || obj.peer || obj.id) $('add-peer-id').value = obj.node || obj.peer || obj.id;
      if (obj.name || obj.alias) $('add-alias').value = obj.name || obj.alias;
      if (obj.key) $('add-key').value = obj.key;
      if (obj.host) { $('add-host').value = obj.host; $('add-gw-host').value = obj.host; }
      if (obj.port) { $('add-port').value = obj.port; $('add-gw-port').value = obj.port; }
      if (obj.pass) {
        $('add-pass').value = obj.pass;
        if (state.data?.self?.managed) setAddMode('gw');
      }
      showToast('Filled fields from invite JSON');
    } catch { /* ignore partial paste */ }
  });

  $('form-add-peer').addEventListener('submit', async (e) => {
    e.preventDefault();
    const peer = $('add-peer-id').value.trim();
    const alias = $('add-alias').value.trim();
    const payload = { peer, alias };
    if (state.addMode === 'gw') {
      payload.verify_only = true;
      payload.pass = $('add-pass').value.trim();
      const gh = $('add-gw-host').value.trim();
      const gp = parseInt($('add-gw-port').value || '0', 10);
      if (gh) payload.host = gh;
      if (gp > 0) payload.port = gp;
    } else {
      payload.key = $('add-key').value.trim();
      payload.host = $('add-host').value.trim();
      payload.port = parseInt($('add-port').value || '0', 10);
      const p = $('add-pass').value.trim();
      if (p) payload.pass = p;
    }
    try {
      const res = await apiPost('/mesa-chat/api/peer/add', payload);
      closeModal('modal-add');
      if (res.verify_only) {
        showToast(`Submitted ${shortId(res.peer)} for Groundwire verification`);
      } else {
        showToast(`Added ${shortId(res.peer)}`);
        state.selectedPeer = res.peer;
      }
      await pollNow(true);
    } catch (err) {
      showToast(err.message, true);
    }
  });

  $('btn-profile').onclick = openProfileModal;
  $('form-profile').addEventListener('submit', async (e) => {
    e.preventDefault();
    try {
      await apiPost('/mesa-chat/api/profile', {
        name: $('prof-name').value.trim(),
        bio: $('prof-bio').value.trim(),
      });
      closeModal('modal-profile');
      showToast('Public profile published');
      await pollNow(true);
    } catch (err) {
      showToast(err.message, true);
    }
  });

  $('btn-peer-info').onclick = openPeerModal;
  $('form-peer-meta').addEventListener('submit', async (e) => {
    e.preventDefault();
    if (!state.selectedPeer) return;
    try {
      await apiPost('/mesa-chat/api/peer/meta', {
        peer: state.selectedPeer,
        alias: $('peer-alias-input').value.trim(),
      });
      closeModal('modal-peer');
      showToast('Saved nickname');
      await pollNow(true);
    } catch (err) {
      showToast(err.message, true);
    }
  });

  $('btn-remove-peer').onclick = async () => {
    if (!state.selectedPeer) return;
    if (!window.confirm(`Remove ${shortId(state.selectedPeer)} from your Mesa peer cards?`)) return;
    try {
      await apiPost('/mesa-chat/api/peer/remove', { peer: state.selectedPeer });
      closeModal('modal-peer');
      state.selectedPeer = null;
      showToast('Peer removed');
      await pollNow(true);
    } catch (err) {
      showToast(err.message, true);
    }
  };

  $('btn-back').onclick = () => {
    state.selectedPeer = null;
    renderThread();
  };

  $('btn-cancel-reply').onclick = () => setReply(null);

  const input = $('composer-input');
  input.addEventListener('input', () => {
    input.style.height = 'auto';
    input.style.height = `${Math.min(input.scrollHeight, 140)}px`;
  });
  input.addEventListener('keydown', (e) => {
    if (e.key === 'Enter' && !e.shiftKey) {
      e.preventDefault();
      $('composer-form').requestSubmit();
    }
  });

  $('composer-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    if (!state.selectedPeer) return;
    const body = input.value.trim();
    if (!body) return;
    const btn = $('btn-send');
    btn.disabled = true;
    try {
      const payload = { peer: state.selectedPeer, body };
      if (state.replyTo) payload.reply = state.replyTo.id;
      await apiPost('/mesa-chat/api/send', payload);
      input.value = '';
      input.style.height = 'auto';
      setReply(null);
      await pollNow(true);
      const scroll = $('messages-scroll');
      scroll.scrollTop = scroll.scrollHeight;
    } catch (err) {
      showToast(err.message, true);
    } finally {
      btn.disabled = false;
      input.focus();
    }
  });

  document.addEventListener('visibilitychange', () => {
    if (!document.hidden) pollNow(false);
    schedulePoll();
  });
}

window.addEventListener('DOMContentLoaded', async () => {
  wireEvents();
  await pollNow(true);
  schedulePoll();
});

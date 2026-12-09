// Full-stack React + Next.js/Express baseline: Collaborative 3-Column Kanban Board
// --- shared/kanban.ts ---
export interface Card { id: number; title: string; col: number; }
export interface KanbanState { nextId: number; cards: Card[]; }
export type KanbanAction =
  | { type: "add"; title: string }
  | { type: "left"; id: number }
  | { type: "right"; id: number }
  | { type: "del"; id: number };

export function reduceKanban(s: KanbanState, a: KanbanAction): KanbanState | { error: string } {
  switch (a.type) {
    case "add": {
      const title = a.title.trim();
      if (!title) return { error: "Card title required" };
      return { nextId: s.nextId + 1, cards: [...s.cards, { id: s.nextId, title, col: 0 }] };
    }
    case "left":
      return { ...s, cards: s.cards.map((c) => (c.id === a.id && c.col > 0 ? { ...c, col: c.col - 1 } : c)) };
    case "right":
      return { ...s, cards: s.cards.map((c) => (c.id === a.id && c.col < 2 ? { ...c, col: c.col + 1 } : c)) };
    case "del":
      return { ...s, cards: s.cards.filter((c) => c.id !== a.id) };
  }
}

// --- server/kanbanRoute.ts ---
import type { Request, Response } from "express";
let serverState: KanbanState = {
  nextId: 4,
  cards: [
    { id: 1, title: "Design unified Foil UI", col: 2 },
    { id: 2, title: "Wire optimistic WASM sync", col: 1 },
    { id: 3, title: "Measure React vs Shrine", col: 0 },
  ],
};
const clients = new Set<Response>();
function broadcast() {
  const payload = `data: ${JSON.stringify(serverState)}\n\n`;
  clients.forEach((res) => res.write(payload));
}
export function handleGet(_req: Request, res: Response) { res.json(serverState); }
export function handleStream(req: Request, res: Response) {
  res.writeHead(200, { "Content-Type": "text/event-stream", "Cache-Control": "no-cache" });
  res.write(`data: ${JSON.stringify(serverState)}\n\n`);
  clients.add(res);
  req.on("close", () => clients.delete(res));
}
export function handleAction(req: Request, res: Response) {
  const next = reduceKanban(serverState, req.body as KanbanAction);
  if ("error" in next) return res.status(400).json(next);
  serverState = next;
  broadcast();
  res.json(serverState);
}

// --- client/KanbanApp.tsx ---
"use client";
import React, { useEffect, useState } from "react";
const COLS = ["Todo", "Doing", "Done"];

export function KanbanApp({ initial }: { initial: KanbanState }) {
  const [state, setState] = useState<KanbanState>(initial);
  const [draft, setDraft] = useState("");
  const [query, setQuery] = useState("");
  const [err, setErr] = useState("");

  useEffect(() => {
    const es = new EventSource("/api/kanban/stream");
    es.onmessage = (e) => setState(JSON.parse(e.data));
    return () => es.close();
  }, []);

  async function dispatch(action: KanbanAction) {
    const prev = state;
    const optimistic = reduceKanban(state, action);
    if ("error" in optimistic) { setErr(optimistic.error); return false; }
    setErr("");
    setState(optimistic);
    try {
      const r = await fetch("/api/kanban/act", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(action),
      });
      const data = await r.json();
      if (!r.ok) { setState(prev); setErr(data.error || "Failed"); return false; }
      setState(data);
      return true;
    } catch {
      setState(prev);
      setErr("Network error");
      return false;
    }
  }

  const q = query.trim().toLowerCase();
  const visible = state.cards.filter((c) => !q || c.title.toLowerCase().includes(q));

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Kanban Board</h2>
        <span className="ui-badge info">{state.cards.length} cards</span>
      </div>
      {err && <div className="ui-err">{err}</div>}
      <div className="toolbar">
        <form
          className="ui-form"
          onSubmit={async (e) => {
            e.preventDefault();
            if (await dispatch({ type: "add", title: draft })) setDraft("");
          }}
        >
          <input value={draft} onChange={(e) => setDraft(e.target.value)} placeholder="New card..." />
          <button type="submit" className="ui-primary">Add</button>
        </form>
        <input type="search" value={query} onChange={(e) => setQuery(e.target.value)} placeholder="Search cards..." />
      </div>
      <div className="kanban-grid">
        {COLS.map((name, ci) => {
          const items = visible.filter((c) => c.col === ci);
          return (
            <div key={name} className="kanban-col">
              <div className="kanban-head">
                <strong>{name}</strong>
                <span className="ui-badge">{items.length}</span>
              </div>
              {items.map((c) => (
                <div key={c.id} className="kanban-card">
                  <span>{c.title}</span>
                  <div className="kanban-acts">
                    {ci > 0 && <button onClick={() => dispatch({ type: "left", id: c.id })}>←</button>}
                    {ci < 2 && <button onClick={() => dispatch({ type: "right", id: c.id })}>→</button>}
                    <button onClick={() => dispatch({ type: "del", id: c.id })}>×</button>
                  </div>
                </div>
              ))}
            </div>
          );
        })}
      </div>
    </div>
  );
}

// Client-only React/TypeScript baseline: 3-Column Kanban Board
import React, { useState } from "react";

interface Card { id: number; title: string; col: number; } // 0=Todo, 1=Doing, 2=Done
const COLS = ["Todo", "Doing", "Done"];

export function KanbanApp() {
  const [cards, setCards] = useState<Card[]>([
    { id: 1, title: "Design unified Foil UI", col: 2 },
    { id: 2, title: "Wire optimistic WASM sync", col: 1 },
    { id: 3, title: "Measure React vs Shrine", col: 0 },
  ]);
  const [nextId, setNextId] = useState(4);
  const [draft, setDraft] = useState("");
  const [query, setQuery] = useState("");
  const [err, setErr] = useState("");

  const add = (e: React.FormEvent) => {
    e.preventDefault();
    const title = draft.trim();
    if (!title) { setErr("Card title required"); return; }
    setErr("");
    setCards((xs) => [...xs, { id: nextId, title, col: 0 }]);
    setNextId((n) => n + 1);
    setDraft("");
  };

  const move = (id: number, delta: number) =>
    setCards((xs) => xs.map((c) => (c.id === id ? { ...c, col: Math.max(0, Math.min(2, c.col + delta)) } : c)));
  const del = (id: number) => setCards((xs) => xs.filter((c) => c.id !== id));

  const q = query.trim().toLowerCase();
  const visible = cards.filter((c) => !q || c.title.toLowerCase().includes(q));

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Kanban Board</h2>
        <span className="ui-badge info">{cards.length} cards</span>
      </div>
      {err && <div className="ui-err">{err}</div>}
      <div className="toolbar">
        <form className="ui-form" onSubmit={add}>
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
                    {ci > 0 && <button onClick={() => move(c.id, -1)}>←</button>}
                    {ci < 2 && <button onClick={() => move(c.id, 1)}>→</button>}
                    <button onClick={() => del(c.id)}>×</button>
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

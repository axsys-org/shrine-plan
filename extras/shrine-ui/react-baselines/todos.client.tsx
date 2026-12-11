// Client-only React/TypeScript baseline: TodoMVC with Filter & Search
import React, { useState } from "react";

interface Todo { id: number; text: string; done: boolean; }

export function TodosApp() {
  const [items, setItems] = useState<Todo[]>([
    { id: 1, text: "Eliminate the client/server boundary", done: true },
    { id: 2, text: "Benchmark Shrine UI against React", done: false },
  ]);
  const [nextId, setNextId] = useState(3);
  const [draft, setDraft] = useState("");
  const [filter, setFilter] = useState<"all" | "active" | "done">("all");
  const [query, setQuery] = useState("");
  const [err, setErr] = useState("");

  const add = (e: React.FormEvent) => {
    e.preventDefault();
    const text = draft.trim();
    if (!text) { setErr("Todo cannot be empty"); return; }
    setErr("");
    setItems((xs) => [...xs, { id: nextId, text, done: false }]);
    setNextId((n) => n + 1);
    setDraft("");
  };

  const toggle = (id: number) =>
    setItems((xs) => xs.map((t) => (t.id === id ? { ...t, done: !t.done } : t)));
  const del = (id: number) => setItems((xs) => xs.filter((t) => t.id !== id));
  const clear = () => setItems((xs) => xs.filter((t) => !t.done));

  const q = query.trim().toLowerCase();
  const visible = items.filter((t) => {
    if (filter === "active" && t.done) return false;
    if (filter === "done" && !t.done) return false;
    return !q || t.text.toLowerCase().includes(q);
  });
  const left = items.filter((t) => !t.done).length;
  const done = items.length - left;

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Todos</h2>
        <span className="ui-badge info">{left} remaining</span>
      </div>
      {err && <div className="ui-err">{err}</div>}
      <form className="ui-form" onSubmit={add}>
        <input value={draft} onChange={(e) => setDraft(e.target.value)} placeholder="What needs to be done?" />
        <button type="submit">Add</button>
      </form>
      <div className="toolbar">
        <div className="ui-tabs">
          {(["all", "active", "done"] as const).map((f) => (
            <button key={f} className={filter === f ? "active" : ""} onClick={() => setFilter(f)}>{f}</button>
          ))}
        </div>
        <input type="search" value={query} onChange={(e) => setQuery(e.target.value)} placeholder="Filter todos..." />
      </div>
      {visible.length === 0 ? (
        <p className="ui-empty">No matching todos.</p>
      ) : (
        <ul className="todo-list">
          {visible.map((t) => (
            <li key={t.id} className={t.done ? "todo-row done" : "todo-row"}>
              <input type="checkbox" checked={t.done} onChange={() => toggle(t.id)} />
              <span>{t.text}</span>
              <button onClick={() => del(t.id)}>×</button>
            </li>
          ))}
        </ul>
      )}
      <div className="app-foot">
        <span>{items.length} total</span>
        {done > 0 && <button onClick={clear}>Clear {done} done</button>}
      </div>
    </div>
  );
}

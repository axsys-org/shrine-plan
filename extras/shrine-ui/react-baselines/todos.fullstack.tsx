// Full-stack React + Next.js/Express baseline: Real-Time Optimistic TodoMVC
// --- shared/todos.ts ---
export interface Todo { id: number; text: string; done: boolean; }
export interface TodoState { nextId: number; items: Todo[]; }
export type TodoAction =
  | { type: "add"; text: string }
  | { type: "toggle"; id: number }
  | { type: "del"; id: number }
  | { type: "clear" };

export function reduceTodos(s: TodoState, a: TodoAction, isServer: boolean): TodoState | { error: string } {
  switch (a.type) {
    case "add": {
      const text = a.text.trim();
      if (!text) return { error: "Todo cannot be empty" };
      if (isServer && text.length > 80) return { error: "Server limit: max 80 chars" };
      return { nextId: s.nextId + 1, items: [...s.items, { id: s.nextId, text, done: false }] };
    }
    case "toggle":
      return { ...s, items: s.items.map((t) => (t.id === a.id ? { ...t, done: !t.done } : t)) };
    case "del":
      return { ...s, items: s.items.filter((t) => t.id !== a.id) };
    case "clear":
      return { ...s, items: s.items.filter((t) => !t.done) };
  }
}

// --- server/todosRoute.ts ---
import type { Request, Response } from "express";
let serverState: TodoState = {
  nextId: 3,
  items: [
    { id: 1, text: "Eliminate the client/server boundary", done: true },
    { id: 2, text: "Benchmark Shrine UI against React", done: false },
  ],
};
const clients = new Set<Response>();
function broadcast() {
  const msg = `data: ${JSON.stringify(serverState)}\n\n`;
  clients.forEach((res) => res.write(msg));
}
export function handleGet(_req: Request, res: Response) { res.json(serverState); }
export function handleStream(req: Request, res: Response) {
  res.writeHead(200, { "Content-Type": "text/event-stream", "Cache-Control": "no-cache" });
  res.write(`data: ${JSON.stringify(serverState)}\n\n`);
  clients.add(res);
  req.on("close", () => clients.delete(res));
}
export function handleAction(req: Request, res: Response) {
  const next = reduceTodos(serverState, req.body as TodoAction, true);
  if ("error" in next) return res.status(400).json(next);
  serverState = next;
  broadcast();
  res.json(serverState);
}

// --- client/TodosApp.tsx ---
"use client";
import React, { useEffect, useState } from "react";

export function TodosApp({ initial }: { initial: TodoState }) {
  const [state, setState] = useState<TodoState>(initial);
  const [draft, setDraft] = useState("");
  const [filter, setFilter] = useState<"all" | "active" | "done">("all");
  const [query, setQuery] = useState("");
  const [err, setErr] = useState("");
  const [pending, setPending] = useState(false);

  useEffect(() => {
    const es = new EventSource("/api/todos/stream");
    es.onmessage = (e) => setState(JSON.parse(e.data));
    return () => es.close();
  }, []);

  async function dispatch(action: TodoAction) {
    const prev = state;
    const optimistic = reduceTodos(state, action, false);
    if ("error" in optimistic) { setErr(optimistic.error); return false; }
    setErr("");
    setState(optimistic);
    setPending(true);
    try {
      const r = await fetch("/api/todos/act", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(action),
      });
      const data = await r.json();
      if (!r.ok) { setState(prev); setErr(data.error || "Server rejected"); return false; }
      setState(data);
      return true;
    } catch {
      setState(prev);
      setErr("Network error");
      return false;
    } finally {
      setPending(false);
    }
  }

  const onSubmit = async (e: React.FormEvent) => {
    e.preventDefault();
    if (await dispatch({ type: "add", text: draft })) setDraft("");
  };

  const q = query.trim().toLowerCase();
  const visible = state.items.filter((t) => {
    if (filter === "active" && t.done) return false;
    if (filter === "done" && !t.done) return false;
    return !q || t.text.toLowerCase().includes(q);
  });
  const left = state.items.filter((t) => !t.done).length;
  const done = state.items.length - left;

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Todos</h2>
        <span className="ui-badge info">{left} remaining</span>
      </div>
      {err && <div className="ui-err">{err}</div>}
      <form className="ui-form" onSubmit={onSubmit}>
        <input value={draft} onChange={(e) => setDraft(e.target.value)} placeholder="What needs to be done?" />
        <button type="submit" disabled={pending}>Add</button>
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
              <input type="checkbox" checked={t.done} onChange={() => dispatch({ type: "toggle", id: t.id })} />
              <span>{t.text}</span>
              <button onClick={() => dispatch({ type: "del", id: t.id })}>×</button>
            </li>
          ))}
        </ul>
      )}
      <div className="app-foot">
        <span>{state.items.length} total</span>
        {done > 0 && <button onClick={() => dispatch({ type: "clear" })}>Clear {done} done</button>}
      </div>
    </div>
  );
}

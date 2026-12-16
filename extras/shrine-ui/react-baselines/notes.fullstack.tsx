// Full-stack React + Next.js/Express baseline: Collaborative Master-Detail Notes
// --- shared/notes.ts ---
export interface Note { id: number; title: string; body: string; }
export interface NotesState { nextId: number; items: Note[]; }
export type NotesAction =
  | { type: "new" }
  | { type: "save"; id: number; title: string; body: string }
  | { type: "del"; id: number };

export function reduceNotes(s: NotesState, a: NotesAction): NotesState | { error: string } {
  switch (a.type) {
    case "new":
      return { nextId: s.nextId + 1, items: [...s.items, { id: s.nextId, title: `Note ${s.nextId}`, body: "" }] };
    case "save": {
      const title = a.title.trim();
      if (!title) return { error: "Title cannot be empty" };
      return { ...s, items: s.items.map((n) => (n.id === a.id ? { ...n, title, body: a.body } : n)) };
    }
    case "del":
      return { ...s, items: s.items.filter((n) => n.id !== a.id) };
  }
}

// --- server/notesRoute.ts ---
import type { Request, Response } from "express";
let serverState: NotesState = {
  nextId: 3,
  items: [
    { id: 1, title: "First note", body: "Hello from Shrine UI." },
    { id: 2, title: "Client/Server", body: "One Foil module runs on both sides." },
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
  const next = reduceNotes(serverState, req.body as NotesAction);
  if ("error" in next) return res.status(400).json(next);
  serverState = next;
  broadcast();
  res.json(serverState);
}

// --- client/NotesApp.tsx ---
"use client";
import React, { useEffect, useState } from "react";

export function NotesApp({ initial }: { initial: NotesState }) {
  const [state, setState] = useState<NotesState>(initial);
  const [selId, setSelId] = useState<number>(1);
  const [query, setQuery] = useState("");
  const [editing, setEditing] = useState(false);
  const [draftTitle, setDraftTitle] = useState("");
  const [draftBody, setDraftBody] = useState("");
  const [err, setErr] = useState("");

  useEffect(() => {
    const es = new EventSource("/api/notes/stream");
    es.onmessage = (e) => setState(JSON.parse(e.data));
    return () => es.close();
  }, []);

  async function dispatch(action: NotesAction) {
    const prev = state;
    const optimistic = reduceNotes(state, action);
    if ("error" in optimistic) { setErr(optimistic.error); return false; }
    setErr("");
    setState(optimistic);
    try {
      const r = await fetch("/api/notes/act", {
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
  const filtered = state.items.filter(
    (n) => !q || n.title.toLowerCase().includes(q) || n.body.toLowerCase().includes(q),
  );
  const current = state.items.find((n) => n.id === selId) || filtered[0] || null;

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Notes</h2>
        <button className="ui-primary" onClick={() => dispatch({ type: "new" })}>+ New Note</button>
      </div>
      {err && <div className="ui-err">{err}</div>}
      <div className="ui-split">
        <div className="ui-split-l">
          <input type="search" value={query} onChange={(e) => setQuery(e.target.value)} placeholder="Search notes..." />
          {filtered.map((n) => (
            <div
              key={n.id}
              className={current?.id === n.id ? "ui-pick active" : "ui-pick"}
              onClick={() => { setSelId(n.id); setEditing(false); }}
            >
              <strong>{n.title}</strong>
            </div>
          ))}
        </div>
        <div className="ui-split-r">
          {!current ? (
            <p className="ui-empty">Select or create a note.</p>
          ) : editing ? (
            <form
              onSubmit={async (e) => {
                e.preventDefault();
                if (await dispatch({ type: "save", id: current.id, title: draftTitle, body: draftBody })) {
                  setEditing(false);
                }
              }}
            >
              <input value={draftTitle} onChange={(e) => setDraftTitle(e.target.value)} placeholder="Title" />
              <textarea value={draftBody} onChange={(e) => setDraftBody(e.target.value)} placeholder="Body..." />
              <div className="toolbar">
                <button type="submit" className="ui-primary">Save</button>
                <button type="button" onClick={() => setEditing(false)}>Cancel</button>
              </div>
            </form>
          ) : (
            <div>
              <h3>{current.title}</h3>
              <p>{current.body || "(empty)"}</p>
              <div className="toolbar">
                <button onClick={() => { setDraftTitle(current.title); setDraftBody(current.body); setEditing(true); }}>Edit</button>
                <button onClick={() => dispatch({ type: "del", id: current.id })}>Delete</button>
              </div>
            </div>
          )}
        </div>
      </div>
    </div>
  );
}

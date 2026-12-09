// Client-only React/TypeScript baseline: Master-Detail Notes (hello-grove equivalent)
import React, { useState } from "react";

interface Note { id: number; title: string; body: string; }

export function NotesApp() {
  const [notes, setNotes] = useState<Note[]>([
    { id: 1, title: "First note", body: "Hello from Shrine UI." },
    { id: 2, title: "Client/Server", body: "One Foil module runs on both sides." },
  ]);
  const [nextId, setNextId] = useState(3);
  const [selId, setSelId] = useState<number>(1);
  const [query, setQuery] = useState("");
  const [editing, setEditing] = useState(false);
  const [draftTitle, setDraftTitle] = useState("");
  const [draftBody, setDraftBody] = useState("");
  const [err, setErr] = useState("");

  const q = query.trim().toLowerCase();
  const filtered = notes.filter(
    (n) => !q || n.title.toLowerCase().includes(q) || n.body.toLowerCase().includes(q),
  );
  const current = notes.find((n) => n.id === selId) || filtered[0] || null;

  const startEdit = (n: Note) => {
    setDraftTitle(n.title);
    setDraftBody(n.body);
    setEditing(true);
  };

  const createNote = () => {
    const item = { id: nextId, title: `Note ${nextId}`, body: "" };
    setNotes((xs) => [...xs, item]);
    setNextId((n) => n + 1);
    setSelId(item.id);
    startEdit(item);
  };

  const saveEdit = (e: React.FormEvent) => {
    e.preventDefault();
    if (!current) return;
    if (!draftTitle.trim()) { setErr("Title is required"); return; }
    setErr("");
    setNotes((xs) =>
      xs.map((n) => (n.id === current.id ? { ...n, title: draftTitle.trim(), body: draftBody } : n)),
    );
    setEditing(false);
  };

  const delNote = (id: number) => {
    setNotes((xs) => xs.filter((n) => n.id !== id));
    setEditing(false);
  };

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Notes</h2>
        <button className="ui-primary" onClick={createNote}>+ New Note</button>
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
            <form onSubmit={saveEdit}>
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
                <button onClick={() => startEdit(current)}>Edit</button>
                <button onClick={() => delNote(current.id)}>Delete</button>
              </div>
            </div>
          )}
        </div>
      </div>
    </div>
  );
}

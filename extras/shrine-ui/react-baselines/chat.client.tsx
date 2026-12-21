// Client-only React/TypeScript baseline: Chat Room
import React, { useState } from "react";

interface Msg { id: number; author: string; text: string; at: number; }

export function ChatApp() {
  const [msgs, setMsgs] = useState<Msg[]>([
    { id: 1, author: "alice", text: "gm — welcome to Shrine chat", at: 1700000000 },
  ]);
  const [nextId, setNextId] = useState(2);
  const [author, setAuthor] = useState("bob");
  const [draft, setDraft] = useState("");
  const [query, setQuery] = useState("");
  const [err, setErr] = useState("");

  const send = (e: React.FormEvent) => {
    e.preventDefault();
    const who = author.trim() || "anon";
    const text = draft.trim();
    if (!text) { setErr("Message cannot be empty"); return; }
    if (text.length > 200) { setErr("Max 200 chars"); return; }
    setErr("");
    setMsgs((xs) => [...xs, { id: nextId, author: who, text, at: Math.floor(Date.now() / 1000) }]);
    setNextId((n) => n + 1);
    setDraft("");
  };

  const q = query.trim().toLowerCase();
  const visible = msgs.filter(
    (m) => !q || m.text.toLowerCase().includes(q) || m.author.toLowerCase().includes(q),
  );

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Chat Room</h2>
        <span className="ui-badge info">{msgs.length} messages</span>
      </div>
      {err && <div className="ui-err">{err}</div>}
      <div className="toolbar">
        <input value={author} onChange={(e) => setAuthor(e.target.value)} placeholder="Your name" />
        <input type="search" value={query} onChange={(e) => setQuery(e.target.value)} placeholder="Search chat..." />
      </div>
      <div className="chat-log">
        {visible.map((m) => (
          <div key={m.id} className="chat-msg">
            <span className="chat-who">{m.author}</span>
            <span className="chat-txt">{m.text}</span>
          </div>
        ))}
      </div>
      <form className="ui-form" onSubmit={send}>
        <input value={draft} onChange={(e) => setDraft(e.target.value)} placeholder="Say something..." />
        <button type="submit" className="ui-primary">Send</button>
      </form>
    </div>
  );
}

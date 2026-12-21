// Full-stack React + Next.js/Express baseline: Real-Time Multi-User Chat Room
// --- shared/chat.ts ---
export interface Msg { id: number; author: string; text: string; at: number; }
export interface ChatState { nextId: number; msgs: Msg[]; }
export type ChatAction = { type: "send"; author: string; text: string; now: number };

export function reduceChat(s: ChatState, a: ChatAction, isServer: boolean): ChatState | { error: string } {
  const who = a.author.trim() || "anon";
  const text = a.text.trim();
  if (!text) return { error: "Message cannot be empty" };
  if (isServer && text.length > 200) return { error: "Server limit: max 200 chars" };
  return { nextId: s.nextId + 1, msgs: [...s.msgs, { id: s.nextId, author: who, text, at: a.now }] };
}

// --- server/chatRoute.ts ---
import type { Request, Response } from "express";
let serverState: ChatState = {
  nextId: 2,
  msgs: [{ id: 1, author: "alice", text: "gm — welcome to Shrine chat", at: 1700000000 }],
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
  const act: ChatAction = { ...req.body, now: Math.floor(Date.now() / 1000) };
  const next = reduceChat(serverState, act, true);
  if ("error" in next) return res.status(400).json(next);
  serverState = next;
  broadcast();
  res.json(serverState);
}

// --- client/ChatApp.tsx ---
"use client";
import React, { useEffect, useState } from "react";

export function ChatApp({ initial }: { initial: ChatState }) {
  const [state, setState] = useState<ChatState>(initial);
  const [author, setAuthor] = useState("bob");
  const [draft, setDraft] = useState("");
  const [query, setQuery] = useState("");
  const [err, setErr] = useState("");
  const [pending, setPending] = useState(false);

  useEffect(() => {
    const es = new EventSource("/api/chat/stream");
    es.onmessage = (e) => setState(JSON.parse(e.data));
    return () => es.close();
  }, []);

  async function onSubmit(e: React.FormEvent) {
    e.preventDefault();
    const act: ChatAction = { type: "send", author, text: draft, now: Math.floor(Date.now() / 1000) };
    const prev = state;
    const optimistic = reduceChat(state, act, false);
    if ("error" in optimistic) { setErr(optimistic.error); return; }
    setErr("");
    setState(optimistic);
    setDraft("");
    setPending(true);
    try {
      const r = await fetch("/api/chat/act", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(act),
      });
      const data = await r.json();
      if (!r.ok) { setState(prev); setErr(data.error || "Rejected"); }
      else setState(data);
    } catch {
      setState(prev);
      setErr("Network error");
    } finally {
      setPending(false);
    }
  }

  const q = query.trim().toLowerCase();
  const visible = state.msgs.filter(
    (m) => !q || m.text.toLowerCase().includes(q) || m.author.toLowerCase().includes(q),
  );

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Chat Room</h2>
        <span className="ui-badge info">{state.msgs.length} messages</span>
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
      <form className="ui-form" onSubmit={onSubmit}>
        <input value={draft} onChange={(e) => setDraft(e.target.value)} placeholder="Say something..." />
        <button type="submit" disabled={pending} className="ui-primary">Send</button>
      </form>
    </div>
  );
}

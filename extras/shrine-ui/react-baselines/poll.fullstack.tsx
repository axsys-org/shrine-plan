// Full-stack React + Next.js/Express baseline: Real-Time Poll with Live SVG Chart
// --- shared/poll.ts ---
export interface Option { id: number; label: string; votes: number; }
export interface PollState { nextId: number; opts: Option[]; }
export type PollAction = { type: "vote"; id: number } | { type: "add"; label: string };

export function reducePoll(s: PollState, a: PollAction): PollState | { error: string } {
  if (a.type === "vote") {
    return { ...s, opts: s.opts.map((o) => (o.id === a.id ? { ...o, votes: o.votes + 1 } : o)) };
  }
  const label = a.label.trim();
  if (!label) return { error: "Option cannot be empty" };
  if (s.opts.some((o) => o.label.toLowerCase() === label.toLowerCase())) {
    return { error: "Option already exists" };
  }
  return { nextId: s.nextId + 1, opts: [...s.opts, { id: s.nextId, label, votes: 1 }] };
}

// --- server/pollRoute.ts ---
import type { Request, Response } from "express";
let serverState: PollState = {
  nextId: 4,
  opts: [
    { id: 1, label: "Foil 1.0", votes: 14 },
    { id: 2, label: "TypeScript", votes: 7 },
    { id: 3, label: "Rust", votes: 9 },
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
  const next = reducePoll(serverState, req.body as PollAction);
  if ("error" in next) return res.status(400).json(next);
  serverState = next;
  broadcast();
  res.json(serverState);
}

// --- client/PollApp.tsx ---
"use client";
import React, { useEffect, useState } from "react";

export function PollApp({ initial }: { initial: PollState }) {
  const [state, setState] = useState<PollState>(initial);
  const [draft, setDraft] = useState("");
  const [err, setErr] = useState("");

  useEffect(() => {
    const es = new EventSource("/api/poll/stream");
    es.onmessage = (e) => setState(JSON.parse(e.data));
    return () => es.close();
  }, []);

  async function dispatch(action: PollAction) {
    const prev = state;
    const optimistic = reducePoll(state, action);
    if ("error" in optimistic) { setErr(optimistic.error); return false; }
    setErr("");
    setState(optimistic);
    try {
      const r = await fetch("/api/poll/act", {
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

  const total = state.opts.reduce((a, o) => a + o.votes, 0);
  const maxV = Math.max(1, ...state.opts.map((o) => o.votes));
  const svgH = 16 + state.opts.length * 34;

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Live Poll</h2>
        <span className="ui-badge info">{total} votes</span>
      </div>
      {err && <div className="ui-err">{err}</div>}
      <svg className="ui-bars" viewBox={`0 0 420 ${svgH}`} role="img">
        {state.opts.map((o, i) => {
          const y = 10 + i * 34;
          const bw = Math.floor((o.votes * 220) / maxV);
          const pct = total === 0 ? 0 : Math.floor((o.votes * 100) / total);
          return (
            <g key={o.id}>
              <text className="bar-lbl" x={0} y={y + 17}>{o.label}</text>
              <rect className="bar-bg" x={110} y={y + 4} width={220} height={18} rx={4} />
              <rect className="bar-fill" x={110} y={y + 4} width={o.votes > 0 && bw < 4 ? 4 : bw} height={18} rx={4} />
              <text className="bar-val" x={338} y={y + 17}>{o.votes} ({pct}%)</text>
            </g>
          );
        })}
      </svg>
      <div className="toolbar">
        {state.opts.map((o) => (
          <button key={o.id} onClick={() => dispatch({ type: "vote", id: o.id })}>+1 {o.label}</button>
        ))}
      </div>
      <form
        className="ui-form"
        onSubmit={async (e) => {
          e.preventDefault();
          if (await dispatch({ type: "add", label: draft })) setDraft("");
        }}
      >
        <input value={draft} onChange={(e) => setDraft(e.target.value)} placeholder="Add poll option..." />
        <button type="submit" className="ui-primary">Add</button>
      </form>
    </div>
  );
}

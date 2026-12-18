// Full-stack React + Next.js/Express baseline: Shared Optimistic Counter (client + API + SSE)
// --- shared/counter.ts ---
export interface CounterState { value: number; past: number[]; future: number[]; }
export type CounterAction =
  | { type: "inc"; step: number }
  | { type: "dec"; step: number }
  | { type: "reset" }
  | { type: "undo" }
  | { type: "redo" };

export function reduceCounter(s: CounterState, a: CounterAction): CounterState | { error: string } {
  switch (a.type) {
    case "inc": return { value: s.value + a.step, past: [...s.past, s.value], future: [] };
    case "dec": return { value: Math.max(0, s.value - a.step), past: [...s.past, s.value], future: [] };
    case "reset": return { value: 0, past: [...s.past, s.value], future: [] };
    case "undo":
      if (!s.past.length) return { error: "Nothing to undo" };
      return { value: s.past[s.past.length - 1], past: s.past.slice(0, -1), future: [s.value, ...s.future] };
    case "redo":
      if (!s.future.length) return { error: "Nothing to redo" };
      return { value: s.future[0], past: [...s.past, s.value], future: s.future.slice(1) };
  }
}

// --- server/counterRoute.ts ---
import type { Request, Response } from "express";
let serverState: CounterState = { value: 0, past: [], future: [] };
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
  const next = reduceCounter(serverState, req.body as CounterAction);
  if ("error" in next) return res.status(400).json(next);
  serverState = next;
  broadcast();
  res.json(serverState);
}

// --- client/CounterApp.tsx ---
"use client";
import React, { useEffect, useState } from "react";

export function CounterApp({ initial }: { initial: CounterState }) {
  const [state, setState] = useState<CounterState>(initial);
  const [step, setStep] = useState("1");
  const [err, setErr] = useState("");
  const [pending, setPending] = useState(false);
  const n = Math.max(1, parseInt(step, 10) || 1);

  useEffect(() => {
    const es = new EventSource("/api/counter/stream");
    es.onmessage = (e) => setState(JSON.parse(e.data));
    return () => es.close();
  }, []);

  async function dispatch(action: CounterAction) {
    const prev = state;
    const optimistic = reduceCounter(state, action);
    if ("error" in optimistic) { setErr(optimistic.error); return; }
    setErr("");
    setState(optimistic);
    setPending(true);
    try {
      const r = await fetch("/api/counter/act", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(action),
      });
      const data = await r.json();
      if (!r.ok) { setState(prev); setErr(data.error || "Failed"); }
      else setState(data);
    } catch {
      setState(prev);
      setErr("Network error");
    } finally {
      setPending(false);
    }
  }

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Counter</h2>
        <span className="ui-badge info">{state.past.length} changes</span>
      </div>
      {err && <div className="ui-err">{err}</div>}
      <div className="counter-big">{state.value}</div>
      <div className="toolbar">
        <input type="text" value={step} onChange={(e) => setStep(e.target.value)} placeholder="Step" />
        <button disabled={pending} onClick={() => dispatch({ type: "dec", step: n })}>-{n}</button>
        <button className="ui-primary" disabled={pending} onClick={() => dispatch({ type: "inc", step: n })}>+{n}</button>
        <button onClick={() => dispatch({ type: "reset" })}>Reset</button>
      </div>
      <div className="app-foot">
        <button disabled={state.past.length === 0} onClick={() => dispatch({ type: "undo" })}>Undo ({state.past.length})</button>
        <button disabled={state.future.length === 0} onClick={() => dispatch({ type: "redo" })}>Redo ({state.future.length})</button>
      </div>
    </div>
  );
}

// Client-only React/TypeScript baseline: Live Voting Poll with SVG Bar Chart
import React, { useState } from "react";

interface Option { id: number; label: string; votes: number; }

export function PollApp() {
  const [opts, setOpts] = useState<Option[]>([
    { id: 1, label: "Foil 1.0", votes: 14 },
    { id: 2, label: "TypeScript", votes: 7 },
    { id: 3, label: "Rust", votes: 9 },
  ]);
  const [nextId, setNextId] = useState(4);
  const [draft, setDraft] = useState("");
  const [err, setErr] = useState("");

  const vote = (id: number) =>
    setOpts((xs) => xs.map((o) => (o.id === id ? { ...o, votes: o.votes + 1 } : o)));

  const addOpt = (e: React.FormEvent) => {
    e.preventDefault();
    const label = draft.trim();
    if (!label) { setErr("Option cannot be empty"); return; }
    if (opts.some((o) => o.label.toLowerCase() === label.toLowerCase())) {
      setErr("Option already exists");
      return;
    }
    setErr("");
    setOpts((xs) => [...xs, { id: nextId, label, votes: 1 }]);
    setNextId((n) => n + 1);
    setDraft("");
  };

  const total = opts.reduce((a, o) => a + o.votes, 0);
  const maxV = Math.max(1, ...opts.map((o) => o.votes));
  const svgH = 16 + opts.length * 34;

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Live Poll</h2>
        <span className="ui-badge info">{total} votes</span>
      </div>
      {err && <div className="ui-err">{err}</div>}
      <svg className="ui-bars" viewBox={`0 0 420 ${svgH}`} role="img">
        {opts.map((o, i) => {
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
        {opts.map((o) => (
          <button key={o.id} onClick={() => vote(o.id)}>+1 {o.label}</button>
        ))}
      </div>
      <form className="ui-form" onSubmit={addOpt}>
        <input value={draft} onChange={(e) => setDraft(e.target.value)} placeholder="Add poll option..." />
        <button type="submit" className="ui-primary">Add</button>
      </form>
    </div>
  );
}

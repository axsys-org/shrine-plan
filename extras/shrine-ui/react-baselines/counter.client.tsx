// Client-only React/TypeScript baseline: Counter with Step & Undo/Redo
import React, { useState } from "react";

interface CounterState {
  value: number;
  past: number[];
  future: number[];
}

export function CounterApp() {
  const [state, setState] = useState<CounterState>({ value: 0, past: [], future: [] });
  const [step, setStep] = useState("1");
  const n = Math.max(1, parseInt(step, 10) || 1);

  const commit = (next: number) =>
    setState((s) => ({ value: next, past: [...s.past, s.value], future: [] }));

  const undo = () =>
    setState((s) =>
      s.past.length === 0
        ? s
        : { value: s.past[s.past.length - 1], past: s.past.slice(0, -1), future: [s.value, ...s.future] },
    );

  const redo = () =>
    setState((s) =>
      s.future.length === 0
        ? s
        : { value: s.future[0], past: [...s.past, s.value], future: s.future.slice(1) },
    );

  return (
    <div className="app-card">
      <div className="app-head">
        <h2>Counter</h2>
        <span className="ui-badge info">{state.past.length} changes</span>
      </div>
      <div className="counter-big">{state.value}</div>
      <div className="toolbar">
        <input type="text" value={step} onChange={(e) => setStep(e.target.value)} placeholder="Step" />
        <button onClick={() => commit(Math.max(0, state.value - n))}>-{n}</button>
        <button className="ui-primary" onClick={() => commit(state.value + n)}>+{n}</button>
        <button onClick={() => commit(0)}>Reset</button>
      </div>
      <div className="app-foot">
        <button disabled={state.past.length === 0} onClick={undo}>Undo ({state.past.length})</button>
        <button disabled={state.future.length === 0} onClick={redo}>Redo ({state.future.length})</button>
      </div>
    </div>
  );
}

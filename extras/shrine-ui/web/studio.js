/**
 * Thin Browser Host for the Foil 1.0 + ~| pug_html Shrine Reactive UI Studio.
 *
 * The ENTIRE Studio chrome (header, hero metrics, app switcher, controls,
 * SSR preview, timeline, side-by-side highlighted code diff, benchmark table,
 * and iteration cards) is authored and rendered in `apps/studio.foil` inside
 * wisp.wasm. This file only bridges browser IO (fetch, SSE panes, portals).
 */

import { h, render, useEffect, useRef, useState } from "./vdom.mjs";
import { ShrineAppPane, foilNodeToVNode, wasmRuntime } from "./shrine-client.mjs";

function FoilStudioHost() {
  const params = new URLSearchParams(window.location.search);
  const initialApp = params.get("app") || "todos";

  const [vdom, setVdom] = useState(null);
  const [liveCfg, setLiveCfg] = useState({ appId: initialApp, mirror: true, delayMs: 0 });

  const benchRef = useRef(null);
  const clientARef = useRef(null);
  const stRef = useRef({
    slots: { app: initialApp, mirror: "1", delay: "0", rmode: "fullstack" },
    actions: [],
    renderSeq: 0,
  });

  function syncSourceSlots() {
    const bench = benchRef.current;
    if (!bench) return;
    const st = stRef.current;
    const row = bench.rows.find((r) => r.id === st.slots.app) || bench.rows[0];
    if (!row) return;
    st.slots.foil_src = row.foil.source;
    st.slots.react_src = st.slots.rmode === "client" ? row.client.source : row.fullstack.source;
  }

  async function renderStudio() {
    const st = stRef.current;
    syncSourceSlots();
    const seq = ++st.renderSeq;
    const res = await wasmRuntime.render({
      appId: "studio",
      mode: "render",
      slots: st.slots,
      actions: st.actions,
    });
    if (seq === st.renderSeq && res.ok && res.data?.vdom) {
      setVdom(res.data.vdom);
      setLiveCfg({
        appId: st.slots.app || "todos",
        mirror: st.slots.mirror !== "0",
        delayMs: Number(st.slots.delay || 0),
      });
    }
  }

  const pushLog = (entry) => {
    const st = stRef.current;
    const cli = entry.client.split(" ").slice(0, 2).join(" ");
    st.actions = [
      ...st.actions.slice(-39),
      { now: 0, is_server: 0, op: "log", arg: "", args: [entry.ts, cli, entry.kind, entry.text] },
    ];
    renderStudio();
  };

  useEffect(() => {
    Promise.all([
      fetch("./bench.json").then((r) => r.json()),
      wasmRuntime.ensureBoot(),
    ])
      .then(([bench, bootInfo]) => {
        benchRef.current = bench;
        stRef.current.slots.boot_lbl = `all 6 WASM apps (${bootInfo.bootMs}ms boot)`;
        renderStudio();
      })
      .catch(console.error);
  }, []);

  const ctx = {
    getSlot(slot, fallback) {
      return slot in stRef.current.slots ? stRef.current.slots[slot] : fallback;
    },
    readFieldValue(slot) {
      return stRef.current.slots[slot] || "";
    },
    setSlot(slot, val) {
      stRef.current.slots[slot] = val;
      renderStudio();
    },
    setSlots(pairs) {
      for (const [k, v] of pairs) stRef.current.slots[k] = v;
      renderStudio();
    },
    async dispatch(op) {
      const st = stRef.current;
      const appId = st.slots.app || "todos";
      if (op === "clear_log") {
        st.actions = [];
        renderStudio();
      } else if (op === "host:rollback" && clientARef.current) {
        clientARef.current.dispatch(
          "add",
          "",
          ["This 92-char todo passes optimistic WASM at 0ms, then native Wisp server rejects & rolls back!"],
          [],
        );
      } else if (op === "host:reset") {
        await fetch(`/api/app/${encodeURIComponent(appId)}/reset`, { method: "POST" });
        st.slots.ssr_html = "";
        renderStudio();
      } else if (op === "host:ssr") {
        if (st.slots.ssr_html) {
          st.slots.ssr_html = "";
          renderStudio();
          return;
        }
        const data = await (await fetch(`/api/app/${encodeURIComponent(appId)}/state`)).json();
        st.slots.ssr_meta = `Native Wisp SSR Output for apps/${appId}.foil (v${data.version}, ${data.serverMs}ms on server)`;
        st.slots.ssr_html = data.ssrHtml || "";
        renderStudio();
      }
    },
    portals: {
      clientA: () =>
        h(ShrineAppPane, {
          key: `A-${liveCfg.appId}`,
          appId: liveCfg.appId,
          clientLabel: "Client A (Tab 1)",
          delayMs: liveCfg.delayMs,
          onLog: pushLog,
          apiRef: clientARef,
        }),
      clientB: () =>
        h(ShrineAppPane, {
          key: `B-${liveCfg.appId}`,
          appId: liveCfg.appId,
          clientLabel: "Client B (Tab 2 · Live SSE Mirror)",
          delayMs: liveCfg.delayMs,
          onLog: pushLog,
        }),
    },
  };

  if (!vdom) {
    return h("div", { className: "studioShell" }, h("div", { className: "appCard loading-card" }, "Booting Foil 1.0 Studio in wisp.wasm…"));
  }
  return foilNodeToVNode(vdom, ctx);
}

render(h(FoilStudioHost, null), document.getElementById("root"));

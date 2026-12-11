/**
 * React-equivalent Virtual DOM, Hooks, Context, Memo, SVG, and Keyed Reconciler.
 *
 * API:
 *   h(type, props, ...children)
 *   Fragment, memo, createContext, useContext
 *   useState, useReducer, useRef, useMemo, useCallback, useEffect, useLayoutEffect
 *   render(vnode, container)
 *
 * Subtree-local dirty scheduling via queueMicrotask ensures typing in one cell
 * only reconciles that cell's subtree without touching sibling cells or losing
 * textarea focus / selection.
 */

const TEXT = Symbol("vdom.text");
const MEMO = Symbol("vdom.memo");
const CONTEXT_PROVIDER = Symbol("vdom.context.provider");
const SVG_NS = "http://www.w3.org/2000/svg";

export const Fragment = Symbol("vdom.fragment");

function flattenChildren(raw, out = []) {
  for (let i = 0; i < raw.length; i++) {
    const c = raw[i];
    if (c === null || c === undefined || typeof c === "boolean") continue;
    if (Array.isArray(c)) {
      flattenChildren(c, out);
    } else if (typeof c === "object" && c.type !== undefined) {
      out.push(c);
    } else {
      out.push({ type: TEXT, props: { nodeValue: String(c) }, key: null, children: [] });
    }
  }
  return out;
}

export function h(type, props, ...rawChildren) {
  const p = props ? { ...props } : {};
  const key = p.key !== undefined && p.key !== null ? String(p.key) : null;
  if ("key" in p) delete p.key;
  const children = flattenChildren(rawChildren);
  if (children.length > 0) p.children = children;
  else if (p.children !== undefined) {
    p.children = flattenChildren(Array.isArray(p.children) ? p.children : [p.children]);
  }
  return { type, props: p, key, children: p.children || [] };
}

export function memo(component, areEqual) {
  return {
    $$typeof: MEMO,
    component,
    areEqual:
      areEqual ||
      ((a, b) => {
        if (a === b) return true;
        const ka = Object.keys(a);
        const kb = Object.keys(b);
        if (ka.length !== kb.length) return false;
        for (const k of ka) {
          if (!Object.is(a[k], b[k])) return false;
        }
        return true;
      }),
  };
}

export function createContext(defaultValue) {
  const ctx = {
    defaultValue,
    Provider(props) {
      return {
        type: CONTEXT_PROVIDER,
        props: { ctx, value: props.value },
        key: null,
        children: props.children || [],
      };
    },
  };
  return ctx;
}

// ── Active hook / context execution state ───────────────────────────────

let currentInst = null;
let currentHookIdx = 0;
let pendingEffects = [];
let pendingLayoutEffects = [];
const dirtyInstances = new Set();
let flushScheduled = false;
let renderPass = 0;

function scheduleInstanceUpdate(inst) {
  if (inst.unmounted) return;
  dirtyInstances.add(inst);
  if (!flushScheduled) {
    flushScheduled = true;
    queueMicrotask(flushUpdates);
  }
}

function flushUpdates() {
  flushScheduled = false;
  // Re-render shallower instances first so parents update before children
  const list = Array.from(dirtyInstances).sort((a, b) => a.depth - b.depth);
  dirtyInstances.clear();
  for (const inst of list) {
    if (inst.unmounted) continue;
    rerenderComponent(inst);
  }
  runLayoutEffects();
  schedulePassiveEffects();
}

function depsChanged(prev, next) {
  if (!prev || !next || prev.length !== next.length) return true;
  for (let i = 0; i < prev.length; i++) {
    if (!Object.is(prev[i], next[i])) return true;
  }
  return false;
}

export function useState(initial) {
  const inst = currentInst;
  const idx = currentHookIdx++;
  if (inst.hooks.length <= idx) {
    const val = typeof initial === "function" ? initial() : initial;
    const setter = (next) => {
      const hook = inst.hooks[idx];
      const nextVal = typeof next === "function" ? next(hook.value) : next;
      if (!Object.is(hook.value, nextVal)) {
        hook.value = nextVal;
        scheduleInstanceUpdate(inst);
      }
    };
    inst.hooks.push({ value: val, setter });
  }
  const hook = inst.hooks[idx];
  return [hook.value, hook.setter];
}

export function useReducer(reducer, initialArg, init) {
  const inst = currentInst;
  const idx = currentHookIdx++;
  if (inst.hooks.length <= idx) {
    const val = init ? init(initialArg) : initialArg;
    const hook = { value: val, reducer };
    hook.dispatch = (action) => {
      const nextVal = hook.reducer(hook.value, action);
      if (!Object.is(hook.value, nextVal)) {
        hook.value = nextVal;
        scheduleInstanceUpdate(inst);
      }
    };
    inst.hooks.push(hook);
  } else {
    inst.hooks[idx].reducer = reducer;
  }
  const hook = inst.hooks[idx];
  return [hook.value, hook.dispatch];
}

export function useRef(initial) {
  const inst = currentInst;
  const idx = currentHookIdx++;
  if (inst.hooks.length <= idx) {
    inst.hooks.push({ current: initial });
  }
  return inst.hooks[idx];
}

export function useMemo(factory, deps) {
  const inst = currentInst;
  const idx = currentHookIdx++;
  if (inst.hooks.length <= idx) {
    const entry = { value: factory(), deps };
    inst.hooks.push(entry);
    return entry.value;
  }
  const entry = inst.hooks[idx];
  if (depsChanged(entry.deps, deps)) {
    entry.value = factory();
    entry.deps = deps;
  }
  return entry.value;
}

export function useCallback(fn, deps) {
  return useMemo(() => fn, deps);
}

export function useEffect(fn, deps) {
  const inst = currentInst;
  const idx = currentHookIdx++;
  if (inst.hooks.length <= idx) {
    const entry = { kind: "effect", fn, deps, cleanup: null };
    inst.hooks.push(entry);
    pendingEffects.push({ inst, entry });
  } else {
    const entry = inst.hooks[idx];
    if (depsChanged(entry.deps, deps)) {
      entry.fn = fn;
      entry.deps = deps;
      pendingEffects.push({ inst, entry });
    }
  }
}

export function useLayoutEffect(fn, deps) {
  const inst = currentInst;
  const idx = currentHookIdx++;
  if (inst.hooks.length <= idx) {
    const entry = { kind: "layout", fn, deps, cleanup: null };
    inst.hooks.push(entry);
    pendingLayoutEffects.push({ inst, entry });
  } else {
    const entry = inst.hooks[idx];
    if (depsChanged(entry.deps, deps)) {
      entry.fn = fn;
      entry.deps = deps;
      pendingLayoutEffects.push({ inst, entry });
    }
  }
}

export function useContext(ctx) {
  const inst = currentInst;
  let cur = inst.parent;
  while (cur) {
    if (cur.vnode.type === CONTEXT_PROVIDER && cur.vnode.props.ctx === ctx) {
      cur.consumers.add(inst);
      inst.contextSubs.add(cur);
      return cur.vnode.props.value;
    }
    cur = cur.parent;
  }
  return ctx.defaultValue;
}

function runLayoutEffects() {
  const list = pendingLayoutEffects;
  pendingLayoutEffects = [];
  for (const { inst, entry } of list) {
    if (inst.unmounted) continue;
    if (typeof entry.cleanup === "function") {
      try {
        entry.cleanup();
      } catch (e) {
        console.error(e);
      }
    }
    const clean = entry.fn();
    entry.cleanup = typeof clean === "function" ? clean : null;
  }
}

function schedulePassiveEffects() {
  if (pendingEffects.length === 0) return;
  const list = pendingEffects;
  pendingEffects = [];
  queueMicrotask(() => {
    for (const { inst, entry } of list) {
      if (inst.unmounted) continue;
      if (typeof entry.cleanup === "function") {
        try {
          entry.cleanup();
        } catch (e) {
          console.error(e);
        }
      }
      const clean = entry.fn();
      entry.cleanup = typeof clean === "function" ? clean : null;
    }
  });
}

// ── DOM Property Patching ───────────────────────────────────────────────

function setRef(ref, val) {
  if (!ref) return;
  if (typeof ref === "function") ref(val);
  else if (typeof ref === "object") ref.current = val;
}

function patchProps(dom, prevProps, nextProps, isSvg) {
  const prev = prevProps || {};
  const next = nextProps || {};

  // Remove old props
  for (const k in prev) {
    if (k === "children" || k === "key" || k === "ref") continue;
    if (!(k in next)) {
      if (k.startsWith("on") && k.length > 2) {
        const ev = k.slice(2).toLowerCase();
        if (dom.__listeners && dom.__listeners[ev]) {
          dom.__listeners[ev].fn = null;
        }
      } else if (k === "dangerouslySetInnerHTML") {
        dom.innerHTML = "";
      } else if (k === "className" || k === "class") {
        if (isSvg) dom.removeAttribute("class");
        else dom.className = "";
      } else if (k === "style") {
        dom.removeAttribute("style");
      } else if (k === "value" && (dom.tagName === "INPUT" || dom.tagName === "TEXTAREA" || dom.tagName === "SELECT")) {
        dom.value = "";
        dom.removeAttribute("value");
      } else if (k === "checked" && dom.tagName === "INPUT") {
        dom.checked = false;
        dom.removeAttribute("checked");
      } else if (!isSvg && (k === "disabled" || k === "readOnly" || k === "multiple" || k === "selected")) {
        dom[k] = false;
        dom.removeAttribute(k);
      } else {
        dom.removeAttribute(k);
      }
    }
  }

  // Apply new/changed props
  for (const k in next) {
    if (k === "children" || k === "key" || k === "ref") continue;
    const pv = prev[k];
    const nv = next[k];
    if (Object.is(pv, nv)) continue;

    if (k.startsWith("on") && k.length > 2) {
      const ev = k.slice(2).toLowerCase();
      if (!dom.__listeners) dom.__listeners = {};
      if (!dom.__listeners[ev]) {
        const slot = { fn: nv };
        dom.__listeners[ev] = slot;
        dom.addEventListener(ev, (e) => {
          if (slot.fn) slot.fn(e);
        });
      } else {
        dom.__listeners[ev].fn = nv;
      }
    } else if (k === "dangerouslySetInnerHTML") {
      const html = nv?.__html ?? "";
      if (dom.innerHTML !== html) dom.innerHTML = html;
    } else if (k === "className" || k === "class") {
      if (isSvg) dom.setAttribute("class", nv || "");
      else dom.className = nv || "";
    } else if (k === "style") {
      if (typeof nv === "string") {
        dom.style.cssText = nv;
      } else if (nv && typeof nv === "object") {
        if (typeof pv === "string") dom.style.cssText = "";
        else if (pv && typeof pv === "object") {
          for (const sk in pv) {
            if (!(sk in nv)) dom.style[sk] = "";
          }
        }
        for (const sk in nv) {
          const sv = nv[sk];
          if (sk.startsWith("--")) dom.style.setProperty(sk, sv ?? "");
          else dom.style[sk] = sv ?? "";
        }
      } else {
        dom.removeAttribute("style");
      }
    } else if (k === "value" && (dom.tagName === "INPUT" || dom.tagName === "TEXTAREA" || dom.tagName === "SELECT")) {
      const str = nv === null || nv === undefined ? "" : String(nv);
      if (dom.value !== str) dom.value = str;
    } else if (k === "checked" && dom.tagName === "INPUT") {
      dom.checked = Boolean(nv);
    } else if (!isSvg && (k === "disabled" || k === "readOnly" || k === "multiple" || k === "selected")) {
      dom[k] = Boolean(nv);
    } else if (nv === false || nv === null || nv === undefined) {
      dom.removeAttribute(k);
    } else if (nv === true) {
      dom.setAttribute(k, "");
    } else {
      dom.setAttribute(k, String(nv));
    }
  }

  if (prev.ref !== next.ref) {
    if (prev.ref) setRef(prev.ref, null);
    if (next.ref) setRef(next.ref, dom);
  }
}

// ── Instance DOM Helpers ────────────────────────────────────────────────

function getFirstDom(inst) {
  if (!inst) return null;
  if (inst.dom) return inst.dom;
  if (inst.child) return getFirstDom(inst.child);
  if (inst.children) {
    for (const c of inst.children) {
      const d = getFirstDom(c);
      if (d) return d;
    }
  }
  return null;
}

function collectDoms(inst, out = []) {
  if (!inst) return out;
  if (inst.dom) {
    out.push(inst.dom);
    return out;
  }
  if (inst.child) collectDoms(inst.child, out);
  if (inst.children) {
    for (const c of inst.children) collectDoms(c, out);
  }
  return out;
}

function insertInstanceBefore(inst, parentDom, beforeNode) {
  const doms = collectDoms(inst);
  for (const d of doms) {
    if (d.parentNode !== parentDom || d.nextSibling !== beforeNode) {
      parentDom.insertBefore(d, beforeNode || null);
    }
  }
}

function getNextSiblingAnchor(inst) {
  // Find the first DOM node following `inst` in its parent
  let cur = inst;
  while (cur && cur.parent) {
    const p = cur.parent;
    if (p.children) {
      const idx = p.children.indexOf(cur);
      if (idx !== -1) {
        for (let i = idx + 1; i < p.children.length; i++) {
          const d = getFirstDom(p.children[i]);
          if (d) return d;
        }
      }
    }
    if (p.dom) return null; // reached an element boundary
    cur = p;
  }
  return null;
}

// ── Mount, Patch, Unmount ───────────────────────────────────────────────

function isComponentType(type) {
  return typeof type === "function" || (type && typeof type === "object" && type.$$typeof === MEMO);
}

function runComponent(inst, vnode) {
  const fn = typeof vnode.type === "function" ? vnode.type : vnode.type.component;
  const prevInst = currentInst;
  const prevIdx = currentHookIdx;
  currentInst = inst;
  currentHookIdx = 0;
  inst.lastRenderPass = renderPass;
  let rendered;
  try {
    rendered = fn(vnode.props);
  } catch (err) {
    console.error("[vdom] component render error:", err);
    rendered = h("div", { className: "diag-box" }, `Render error: ${String(err?.message || err)}`);
  } finally {
    currentInst = prevInst;
    currentHookIdx = prevIdx;
  }
  if (rendered === null || rendered === undefined || typeof rendered === "boolean") {
    return { type: TEXT, props: { nodeValue: "" }, key: null, children: [] };
  }
  if (Array.isArray(rendered)) {
    return h(Fragment, null, ...rendered);
  }
  if (typeof rendered !== "object" || rendered.type === undefined) {
    return { type: TEXT, props: { nodeValue: String(rendered) }, key: null, children: [] };
  }
  return rendered;
}

function mount(vnode, parentDom, beforeNode, parentInst, isSvg) {
  const depth = parentInst ? parentInst.depth + 1 : 0;
  const inst = {
    vnode,
    parent: parentInst,
    parentDom,
    depth,
    isSvg,
    dom: null,
    child: null,
    children: null,
    hooks: [],
    consumers: new Set(),
    contextSubs: new Set(),
    lastRenderPass: 0,
    unmounted: false,
  };

  const { type, props, children } = vnode;

  if (type === TEXT) {
    inst.dom = document.createTextNode(props.nodeValue ?? "");
    parentDom.insertBefore(inst.dom, beforeNode || null);
    return inst;
  }

  if (type === Fragment || type === CONTEXT_PROVIDER) {
    inst.children = children.map((c) => mount(c, parentDom, beforeNode, inst, isSvg));
    return inst;
  }

  if (isComponentType(type)) {
    const childVNode = runComponent(inst, vnode);
    inst.child = mount(childVNode, parentDom, beforeNode, inst, isSvg);
    return inst;
  }

  // Host DOM / SVG element
  const nextSvg = type === "svg" ? true : type === "foreignObject" ? false : isSvg;
  const dom = nextSvg ? document.createElementNS(SVG_NS, type) : document.createElement(type);
  inst.dom = dom;
  patchProps(dom, null, props, nextSvg);
  if (!props.dangerouslySetInnerHTML) {
    inst.children = children.map((c) => mount(c, dom, null, inst, nextSvg));
  } else {
    inst.children = [];
  }
  parentDom.insertBefore(dom, beforeNode || null);
  return inst;
}

function unmount(inst) {
  if (!inst || inst.unmounted) return;
  inst.unmounted = true;
  dirtyInstances.delete(inst);

  // Unsubscribe from context providers
  for (const prov of inst.contextSubs) {
    prov.consumers.delete(inst);
  }
  inst.contextSubs.clear();

  // Run effect cleanups
  for (const hook of inst.hooks) {
    if (hook && typeof hook.cleanup === "function") {
      try {
        hook.cleanup();
      } catch (e) {
        console.error(e);
      }
      hook.cleanup = null;
    }
  }

  if (inst.vnode?.props?.ref) {
    setRef(inst.vnode.props.ref, null);
  }

  if (inst.child) unmount(inst.child);
  if (inst.children) {
    for (const c of inst.children) unmount(c);
  }
  if (inst.dom && inst.dom.parentNode) {
    inst.dom.parentNode.removeChild(inst.dom);
  }
}

function rerenderComponent(inst) {
  const childVNode = runComponent(inst, inst.vnode);
  const anchor = getNextSiblingAnchor(inst);
  inst.child = patch(inst.child, childVNode, inst.parentDom, anchor, inst, inst.isSvg);
}

function patchChildren(oldList, newVNodes, parentDom, endAnchor, parentInst, isSvg) {
  const prev = oldList || [];
  const next = newVNodes || [];

  // Map old children by explicit key (or synthetic positional key for unkeyed nodes)
  const keyedOld = new Map();
  const unkeyedOld = [];
  for (let i = 0; i < prev.length; i++) {
    const c = prev[i];
    if (c.vnode.key !== null) keyedOld.set(c.vnode.key, c);
    else unkeyedOld.push(c);
  }

  const nextInsts = new Array(next.length);
  const used = new Set();
  let unkeyedCursor = 0;

  // First pass: match and patch/mount
  for (let i = 0; i < next.length; i++) {
    const nv = next[i];
    let match = null;
    if (nv.key !== null && keyedOld.has(nv.key)) {
      match = keyedOld.get(nv.key);
    } else if (nv.key === null) {
      while (unkeyedCursor < unkeyedOld.length && used.has(unkeyedOld[unkeyedCursor])) {
        unkeyedCursor++;
      }
      if (unkeyedCursor < unkeyedOld.length) {
        match = unkeyedOld[unkeyedCursor++];
      }
    }

    if (match) {
      used.add(match);
      nextInsts[i] = patch(match, nv, parentDom, endAnchor, parentInst, isSvg);
    } else {
      nextInsts[i] = mount(nv, parentDom, endAnchor, parentInst, isSvg);
    }
  }

  // Unmount unused old instances
  for (const c of prev) {
    if (!used.has(c)) unmount(c);
  }

  // Ensure exact DOM ordering from right to left (only moves nodes that actually changed order)
  let anchor = endAnchor || null;
  for (let i = nextInsts.length - 1; i >= 0; i--) {
    const inst = nextInsts[i];
    insertInstanceBefore(inst, parentDom, anchor);
    const first = getFirstDom(inst);
    if (first) anchor = first;
  }

  return nextInsts;
}

function patch(oldInst, nextVNode, parentDom, beforeNode, parentInst, isSvg) {
  if (!oldInst) {
    return mount(nextVNode, parentDom, beforeNode, parentInst, isSvg);
  }

  const prevVNode = oldInst.vnode;
  if (prevVNode.type !== nextVNode.type || prevVNode.key !== nextVNode.key) {
    const anchor = getFirstDom(oldInst) || beforeNode;
    const mounted = mount(nextVNode, parentDom, anchor, parentInst, isSvg);
    unmount(oldInst);
    return mounted;
  }

  oldInst.parent = parentInst;
  oldInst.parentDom = parentDom;
  oldInst.isSvg = isSvg;

  // Text node
  if (nextVNode.type === TEXT) {
    const text = nextVNode.props.nodeValue ?? "";
    if (oldInst.dom.nodeValue !== text) oldInst.dom.nodeValue = text;
    oldInst.vnode = nextVNode;
    return oldInst;
  }

  // Fragment
  if (nextVNode.type === Fragment) {
    oldInst.vnode = nextVNode;
    oldInst.children = patchChildren(oldInst.children, nextVNode.children, parentDom, beforeNode, oldInst, isSvg);
    return oldInst;
  }

  // Context Provider
  if (nextVNode.type === CONTEXT_PROVIDER) {
    const changed = !Object.is(prevVNode.props.value, nextVNode.props.value);
    oldInst.vnode = nextVNode;
    const beforePass = ++renderPass;
    oldInst.children = patchChildren(oldInst.children, nextVNode.children, parentDom, beforeNode, oldInst, isSvg);
    if (changed) {
      for (const consumer of oldInst.consumers) {
        if (consumer.lastRenderPass < beforePass) {
          scheduleInstanceUpdate(consumer);
        }
      }
    }
    return oldInst;
  }

  // Function or Memo Component
  if (isComponentType(nextVNode.type)) {
    if (nextVNode.type.$$typeof === MEMO && nextVNode.type.areEqual(prevVNode.props, nextVNode.props)) {
      oldInst.vnode = nextVNode;
      return oldInst;
    }
    oldInst.vnode = nextVNode;
    const childVNode = runComponent(oldInst, nextVNode);
    oldInst.child = patch(oldInst.child, childVNode, parentDom, beforeNode, oldInst, isSvg);
    return oldInst;
  }

  // Host DOM / SVG element
  const nextSvg = nextVNode.type === "svg" ? true : nextVNode.type === "foreignObject" ? false : isSvg;
  patchProps(oldInst.dom, prevVNode.props, nextVNode.props, nextSvg);
  oldInst.vnode = nextVNode;
  if (!nextVNode.props.dangerouslySetInnerHTML) {
    oldInst.children = patchChildren(oldInst.children, nextVNode.children, oldInst.dom, null, oldInst, nextSvg);
  } else {
    if (oldInst.children) {
      for (const c of oldInst.children) unmount(c);
      oldInst.children = [];
    }
  }
  return oldInst;
}

// ── Public Root Mount ───────────────────────────────────────────────────

const roots = new WeakMap();

export function render(vnode, container) {
  const prev = roots.get(container) || null;
  if (!prev) container.innerHTML = "";
  const next = patch(prev, vnode, container, null, null, false);
  roots.set(container, next);
  runLayoutEffects();
  schedulePassiveEffects();
  return next;
}

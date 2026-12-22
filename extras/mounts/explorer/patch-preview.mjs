import { GooPatch } from "mash-patch";

// Mash 16b8a907 supports pointer moves but has no programmatic preview.
// Keep its capture, hit testing, rendering and pending-operation machinery.
class PreviewPatch extends GooPatch {
  #preview;

  get previewingNodeMove() {
    return !!this.#preview;
  }

  suspend() {
    this.#preview?.cancel("suspended");
    super.suspend();
  }

  admit(frame) {
    const result = super.admit(frame);
    if (result === "installed") this.#preview?.cancel("projection-changed");
    return result;
  }

  beginNodeMovePreview(targets) {
    if (this.#preview || !this.editable || this.pending.size ||
        this.gestures.draft || !targets.length) return;
    const nodes = new Map();
    for (const target of targets) {
      const node = this.index.node(target);
      if (!node?.draggable || nodes.has(target.node)) return;
      const { x, y } = node.rect;
      nodes.set(target.node, { target: { ...target }, baseOrigin: { x, y } });
    }
    const basis = this.basis;
    const capture = this.capture("move-nodes", targets);
    if (!capture) return;
    const controller = new AbortController();
    const cancel = (reason) => {
      if (controller.signal.aborted) return;
      this.#preview = undefined;
      if (reason !== "submitted") {
        this.adapter.discardCapture?.(capture);
        this.rebuildOrigins();
      }
      controller.abort(reason);
    };
    const live = () => {
      if (controller.signal.aborted) return false;
      if (this.editable && !this.pending.size && !this.gestures.draft &&
          this.basis.viewSeq === basis.viewSeq) return true;
      cancel("stale-preview");
      return false;
    };
    this.#preview = {
      signal: controller.signal,
      cancel,
      update: (positions) => {
        if (!live()) return false;
        const next = new Map();
        for (const { target, origin: { x, y } } of positions) {
          const node = nodes.get(target.node);
          if (!node || node.target.lifetime !== target.lifetime || next.has(target.node) ||
              !Number.isFinite(x) || !Number.isFinite(y)) throw new Error("Invalid preview position");
          next.set(target.node, { x, y });
        }
        if (next.size !== nodes.size) throw new Error("Incomplete move preview");
        const before = new Map(this.origins);
        for (const [key, origin] of next) this.origins.set(key, origin);
        this.paintOrigins(before);
        return true;
      },
      commit: () => {
        if (!live()) return;
        const moves = Array.from(nodes, ([key, node]) => ({
          ...node, proposedOrigin: this.origins.get(key) ?? node.baseOrigin,
        }));
        if (moves.every(({ baseOrigin: a, proposedOrigin: b }) => a.x === b.x && a.y === b.y))
          return cancel("unchanged");
        this.submit({ kind: "move-nodes", nodes: moves }, capture, basis, crypto.randomUUID());
        cancel("submitted");
        return capture.operationId;
      },
    };
    return this.#preview;
  }
}

// Mash's register module skips existing definitions. Prefer its own implementation
// as soon as the selected workspace supplies one.
if (!GooPatch.prototype.beginNodeMovePreview && !customElements.get("goo-patch"))
  customElements.define("goo-patch", PreviewPatch);

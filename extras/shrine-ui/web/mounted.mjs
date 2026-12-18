import { render } from "./vdom.mjs";
import { foilNodeToVNode } from "./shrine-client.mjs";

const root = document.querySelector("#root");
const notice = document.querySelector("#notice");
const queued = new Map();
let current, writing = false;
function receive(frame) {
  if (!current || frame.revision >= current.revision) current = frame;
  render(foilNodeToVNode(current.node, {dispatch, pendingValue: field => queued.get(field)}), root);
}

// Coalesce pointer samples while awaiting the previous receipt. Never
// automatically rebase an outstanding drag across a conflicting edit.
async function dispatch(op, value) {
  if (root.inert) return;
  queued.set(op, value);
  if (writing) return;
  writing = true;
  notice.textContent = "";
  try {
    while (!root.inert && queued.size) {
      const [field, amount] = queued.entries().next().value;
      const body = new URLSearchParams({revision: current.revision, field, value: amount});
      queued.delete(field);
      const response = await fetch("set", {method: "POST", body});
      const frame = await response.json();
      receive(frame);
      if (!response.ok || current.revision !== frame.revision) {
        notice.textContent = response.status === 422 ? "Value rejected" : "Scene changed. Try again.";
        break;
      }
    }
  } catch {
    notice.textContent = "Could not confirm edit";
  } finally {
    queued.clear();
    writing = false;
    receive(current);
  }
}
const feed = new EventSource("stream");
feed.onmessage = event => {
  if (root.inert) notice.textContent = "";
  root.inert = false;
  receive(JSON.parse(event.data));
};
feed.onerror = () => {
  root.inert = true;
  notice.textContent = "Disconnected";
};

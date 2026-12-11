/**
 * Shared wire protocol encoder between JS (Node server / Browser WASM worker)
 * and the compiled Shrine Reaver host (`shrine-app-host.rvr`).
 *
 * Newlines inside strings are encoded as ASCII RS (0x1e) so every record sits
 * safely on a single line; multi-field form arguments are joined by US (0x1f).
 */

export function escapeNl(s) {
  return String(s ?? "")
    .replace(/\r\n?/g, "\n")
    .replace(/\n/g, "\x1e")
    .replace(/\t/g, " ");
}

export function encodeUiRequest({
  appId,
  mode = "render",
  pending = false,
  err = "",
  slots = {},
  actions = [],
}) {
  const slotEntries = Object.entries(slots || {}).filter(([, v]) => v !== undefined && v !== null);
  const lines = [
    String(appId),
    String(mode),
    `0\t${pending ? 1 : 0}\t${escapeNl(err)}`,
    String(slotEntries.length),
    ...slotEntries.map(([k, v]) => `${escapeNl(k)}\t${escapeNl(v)}`),
    String(actions.length),
    ...actions.map((a) => {
      const now = Number.isFinite(a.now) ? Math.floor(a.now) : 0;
      const isSrv = a.is_server ? 1 : 0;
      const op = escapeNl(a.op || "");
      const arg = escapeNl(a.arg ?? "");
      const args = (a.args || []).map((x) => escapeNl(x).replace(/\x1f/g, " ")).join("\x1f");
      return `${now}\t${isSrv}\t${op}\t${arg}\t${args}`;
    }),
  ];
  return lines.join("\n");
}

export function parseActionSpec(spec) {
  const s = String(spec || "");
  const tab = s.indexOf("\t");
  if (tab < 0) return { op: s, arg: "" };
  return { op: s.slice(0, tab), arg: s.slice(tab + 1) };
}

export function parseSetSpec(spec) {
  const s = String(spec || "");
  if (!s) return [];
  return s.split("\x1f").map((pair) => {
    const tab = pair.indexOf("\t");
    if (tab < 0) return [pair, ""];
    return [pair.slice(0, tab), pair.slice(tab + 1)];
  });
}

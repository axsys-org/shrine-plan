"""Exercise Hello Grove's published editor through the public, headless Eden MCP."""
import argparse
import json
from pathlib import Path
import subprocess
from time import perf_counter_ns


ROOT = Path(__file__).resolve().parents[4]
TARGET = "/0x11/app/hello_grove/notes/first"
HEADLESS_EXTRAS = Path(__file__).parent / "fixtures/hello-grove-headless"


def run(server):
    request_id = 0

    def send(method, params, *, notification=False):
        nonlocal request_id
        message = {"jsonrpc": "2.0", "method": method, "params": params}
        if not notification:
            request_id += 1
            message["id"] = request_id
        server.stdin.write(json.dumps(message) + "\n")
        server.stdin.flush()
        if notification:
            return
        raw = server.stdout.readline()
        assert raw, f"MCP closed during {method}"
        body = json.loads(raw)
        assert body.get("id") == request_id and "result" in body, body
        return body["result"]

    def call(name, arguments, *, expect_error=False):
        result = send("tools/call", {"name": name, "arguments": arguments})
        assert result.get("isError", False) == expect_error, result
        return result

    def discover():
        result = call("goo_actions", {"path": TARGET})["structuredContent"]
        matches = [action for action in result["actions"] if action["label"] == "Save and read"]
        assert len(matches) == 1, result
        return matches[0]

    def contents():
        source = f"(eden..read('{TARGET})).txt_at('/sys/content)"
        return call("eden_eval", {"expression": source})["content"][0]["text"]

    def save(action, inputs, status=200):
        response = call("goo_act", {"handle": action["handle"], "inputs": inputs},
                        expect_error=status != 200)["structuredContent"]
        assert response["status"] == status, response
        return response

    send("initialize", {"protocolVersion": "2025-11-25", "capabilities": {},
                        "clientInfo": {"name": "goo-action-check", "version": "1"}})
    send("notifications/initialized", {}, notification=True)
    tools = {tool["name"] for tool in send("tools/list", {})["tools"]}
    assert {"goo_actions", "goo_act", "eden_eval"} <= tools, tools
    first = discover()
    started = perf_counter_ns()
    stale = discover()
    discover_ms = (perf_counter_ns() - started) / 1e6
    assert first["handle"] != stale["handle"]
    fields = {field["field"]: field for field in first["inputs"]}
    assert set(fields) == {"input:/sys/lede", "input:/sys/content"}, fields
    assert all(field["kind"] == "text" for field in fields.values()), fields
    print(f'Discovered {first["label"]!r} on {TARGET} with {sorted(fields)}', flush=True)
    assert "Hello from Grove." in contents()

    inputs = {"input:/sys/lede": "First note", "input:/sys/content": "Saved through Goo"}
    started = perf_counter_ns()
    accepted = save(first, inputs)
    act_ms = (perf_counter_ns() - started) / 1e6
    assert "Saved through Goo" in contents()
    replay = save(first, dict(reversed(inputs.items())))
    assert replay["invocation"] == accepted["invocation"]
    assert replay["receipt"] == accepted["receipt"]
    print("Accepted and retried the discovered action:", accepted, flush=True)

    changes = dict(inputs, **{"input:/sys/content": "Freshly discovered edit"})
    conflict = save(stale, changes, 409)
    assert "Object changed" in conflict["receipt"]["error"], conflict
    assert "Saved through Goo" in contents()
    print("The older observation conflicted and preserved the field:", conflict, flush=True)
    fresh = save(discover(), changes)
    assert fresh["receipt"]["coveredOperationIds"] == [accepted["invocation"]], fresh
    assert "Freshly discovered edit" in contents()
    print("Rediscovery accepted the new edit.", flush=True)
    print(f"Single warm MCP round trips: discover {discover_ms:.2f} ms, save {act_ms:.2f} ms.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wisp")
    parser.add_argument("--eden-root", type=Path)
    parser.add_argument("--extras-root", type=Path, default=HEADLESS_EXTRAS,
                        help="mount catalog (default: the stock Hello Grove source, booted headless)")
    args = parser.parse_args()
    command = [ROOT / "x/eden-mcp", "--mount", "hello-grove"]
    for key in ("wisp", "eden_root", "extras_root"):
        if value := getattr(args, key):
            command.extend(["--" + key.replace("_", "-"), value])
    with subprocess.Popen(command, text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as server:
        try:
            run(server)
        finally:
            server.stdin.close()
            try:
                server.wait(timeout=20)
            except subprocess.TimeoutExpired:
                server.terminate()
                server.wait(timeout=20)
        assert server.returncode == 0, server.returncode


if __name__ == "__main__":
    main()

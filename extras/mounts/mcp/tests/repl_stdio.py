"""Fast protocol and dispatch checks for the generic Eden REPL MCP adapter."""
import io
import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from repl_server import Session, serve


def request(method, id=1, **params):
    return {"jsonrpc": "2.0", "id": id, "method": method, "params": params}


INIT = request("initialize", protocolVersion="2025-11-25", capabilities={},
               clientInfo={"name": "test", "version": "1"})
READY = {"jsonrpc": "2.0", "method": "notifications/initialized"}


def tool(name, **arguments):
    return request("tools/call", name=name, arguments=arguments)


def exchange(messages, evaluate=str, evaluate_page=None, surface=None):
    reader = io.BytesIO(b"".join((row if isinstance(row, bytes) else json.dumps(row).encode())
                                 + b"\n" for row in messages))
    writer = io.BytesIO()
    serve(evaluate, evaluate_page=evaluate_page, surface=surface, stdin=reader, stdout=writer)
    return [json.loads(line) for line in writer.getvalue().splitlines()]


class TestStdio(unittest.TestCase):
    def test_discovered_control_identity_and_exact_retry(self):
        guards = dict(target="/0x11/app/note", subject="/0x11/app/note", view="/0x11/gov/note/edit",
                      control="1.2", expected="4", displayed="7", publication="9")
        slots = ["input:/title", "input:/body"]
        descriptors = [
            {"label": "Save", "fields": dict(guards, control=index),
             "inputs": [{"field": slot, "kind": "text"} for slot in slots]}
            for index in ("1.2", "1.3")
        ]
        sent = []
        def surface(route, fields):
            if route == "/shrine/actions":
                self.assertEqual(fields, {"target": guards["target"]})
                return 200, json.dumps({"actions": descriptors})
            self.assertEqual(route, "/shrine/act")
            sent.append(fields)
            if fields["input:/body"] == "changed":
                return 409, '{"error":"Object changed"}'
            return 200, '{"version":5}'

        session = Session(str, None, surface)
        self.assertIn("goo_actions", session.handle(INIT)["result"]["instructions"])
        session.handle(READY)
        listed = session.handle(request("tools/list"))["result"]["tools"]
        self.assertEqual({t["name"] for t in listed} - {"eden_list", "eden_eval", "eden_inspect"},
                         {"goo_actions", "goo_act"})
        def call(name, **kwargs):
            answer = session.handle(tool(name, **kwargs))["result"]
            self.assertEqual(json.loads(answer["content"][0]["text"]), answer["structuredContent"])
            return answer
        first, second = call("goo_actions", path=guards["target"])["structuredContent"]["actions"]
        self.assertEqual((first["label"], second["label"]), ("Save", "Save"))
        self.assertNotEqual(first["handle"], second["handle"])
        self.assertEqual(first["control"], "1.2")
        handle = first["handle"]
        inputs = dict(zip(slots, ["Title", "Body"]))
        accepted = call("goo_act", handle=handle, inputs=inputs)
        again = call("goo_act", handle=handle, inputs=dict(reversed(list(inputs.items()))))
        self.assertEqual(again, accepted)
        identity = accepted["structuredContent"]["invocation"]
        self.assertRegex(identity, "^mcp-[0-9a-f]{64}$")
        self.assertEqual([list(row.items()) for row in sent], [list(sent[0].items())] * 2)
        self.assertEqual(sent[0], guards | inputs | {"invocation": identity})
        self.assertFalse(accepted["isError"])
        self.assertEqual(accepted["structuredContent"]["receipt"], {"version": 5})
        rejected = call("goo_act", handle=handle, inputs=inputs | {"input:/body": "changed"})
        self.assertTrue(rejected["isError"])
        self.assertEqual(rejected["structuredContent"]["status"], 409)
        self.assertNotEqual(rejected["structuredContent"]["invocation"], identity)
        for args in ({"inputs": {"expected": "99"}}, {"inputs": {"input:/other": "X"}},
                     {"inputs": {"input:/body": 7}}, {"expected": "99"}):
            self.assertTrue(call("goo_act", handle=handle, **args)["isError"])
        other = exchange([INIT, READY, tool("goo_act", handle=handle)], surface=surface)
        self.assertTrue(other[-1]["result"]["isError"])
        self.assertEqual(len(sent), 3)

    def test_missing_records_and_malformed_catalogues(self):
        replies = iter([(404, '{"error":"missing"}'), (200, "null"),
                        (200, '{"actions":[{"fields":{}, "inputs":[]}]}'), (200, '{"actions":[]}')])
        responses = exchange([INIT, READY] + [tool("goo_actions", path="/record")] * 4,
                             surface=lambda route, fields: next(replies))[1:]
        self.assertEqual([r["result"]["isError"] for r in responses], [True, True, True, False])
        self.assertEqual(responses[0]["result"]["structuredContent"]["status"], 404)
        self.assertEqual(responses[-1]["result"]["structuredContent"], {"path": "/record", "actions": []})

    def test_handshake_and_recovery_after_errors(self):
        responses = exchange([b"{", request("tools/list"), INIT, request("ping"), READY,
                              request("tools/list", "tools"), request("unknown")])
        bad, early, init, ping, tools, unknown = responses
        self.assertEqual(bad["error"]["code"], -32700)
        self.assertEqual(early["error"]["code"], -32002)
        self.assertEqual(init["result"]["protocolVersion"], "2025-11-25")
        self.assertNotIn("goo_actions", init["result"]["instructions"])
        self.assertEqual(ping["result"], {})
        self.assertEqual(tools["id"], "tools")
        self.assertEqual({t["name"] for t in tools["result"]["tools"]}, {"eden_list", "eden_inspect", "eden_eval"})
        self.assertEqual(unknown["error"]["code"], -32601)

    def test_evaluate_once_preserving_receipts_errors_and_multiline_rendering(self):
        calls = []
        def evaluate(source):
            calls.append(source)
            if source == "offline":
                raise ConnectionResetError("world closed")
            return {"send": "409 Selection changed\nreceipt 7", "bad": "error: unknown type"}[source]
        replies = exchange([INIT, READY, *(tool("eden_eval", expression=s) for s in ("send", "bad", "offline"))], evaluate)[1:]
        self.assertEqual(calls, ["send", "bad", "offline"])
        self.assertEqual([r["result"]["isError"] for r in replies], [False, True, True])
        self.assertEqual(replies[0]["result"]["content"][0]["text"], "409 Selection changed\nreceipt 7")
        self.assertEqual(replies[-1]["result"]["content"][0]["text"], "world closed")

    def test_explicit_path_and_atomic_paging(self):
        pages = []
        def evaluate_page(source, page):
            pages.append((source, page))
            if page > 1:
                raise ValueError("No such page")
            return "40 children" if page else source
        results = exchange([INIT, READY, tool("eden_list", path="/"),
                            tool("eden_inspect", path="/0x11/A B", page=1),
                            tool("eden_inspect", path="/0x11/A B", page=2)], evaluate_page=evaluate_page)[1:]
        self.assertEqual(results[0]["result"]["content"][0]["text"], ":ls /")
        self.assertEqual(pages, [(':ls /', 0), (':inspect "/0x11/A B"', 1), (':inspect "/0x11/A B"', 2)])
        self.assertTrue(results[-1]["result"]["isError"])

    def test_invalid_input_stays_out_of_the_shared_prompt(self):
        calls = []
        invalid = [tool("eden_list", path="relative"), tool("eden_list", path="/", page=True),
                   tool("eden_inspect", path="/\n:cd /elsewhere"), tool("eden_eval", expression="   :cd /x"),
                   tool("eden_eval", expression="call", extra="unused")]
        responses = exchange([INIT, READY, *invalid, tool("absent"), dict(tool("eden_eval", expression="execute"), id=None),
                              {"jsonrpc": "2.0", "method": "tools/call", "params": {"name": "eden_eval",
                               "arguments": {"expression": "execute"}}}], calls.append)[1:]
        self.assertEqual(calls, [])
        self.assertTrue(all(r["result"]["isError"] for r in responses[:-2]))
        self.assertEqual([r["error"]["code"] for r in responses[-2:]], [-32602, -32600])


if __name__ == "__main__":
    unittest.main()

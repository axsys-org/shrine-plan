"""MCP stdio tools for a live Eden REPL. The caller supplies the evaluator."""
import json
import subprocess
import sys
from repl_actions import GooActions, SPECS as GOO_TOOLS, result as action_result
from repl_runtime import MAX_REQUEST, validate_source, validate_page


VERSIONS = ("2025-11-25", "2025-06-18")


def tool(name, description, argument, details, read_only):
    properties = {argument: {"type": "string", "minLength": 1, "description": details}}
    if argument == "path":
        properties["page"] = {
            "type": "integer", "minimum": 0, "default": 0,
            "description": "Zero-based page. A trailing '; :more' means the next page is available.",
        }
    return {
        "name": name,
        "description": description,
        "inputSchema": {
            "type": "object",
            "properties": properties,
            "required": [argument],
            "additionalProperties": False,
        },
        "annotations": {"readOnlyHint": read_only},
    }


PATH = "Absolute Eden namespace path. Start at / to discover the authorities in this world."
TOOLS = {
    spec["name"]: spec for spec in (
        tool("eden_list", "List a page of live namespace children. Explore an authority's lib subtree "
             "to find published modules and hands.", "path", PATH, True),
        tool("eden_inspect", "Inspect a record's metadata, declared type, available operations, "
             "and a page of slot previews.", "path", PATH, True),
        tool("eden_eval", "Evaluate one Foil expression in the live Eden world. Use eden..read "
             "for records and eden..send for published hands. A send can change the world "
             "and returns the hand's receipt.", "expression", "A single-line Foil expression.", False),
    )
}


class RpcError(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


def failure(request_id, code, message):
    return {"jsonrpc": "2.0", "id": request_id, "error": {"code": code, "message": message}}


class Session:
    def __init__(self, evaluate, evaluate_page, surface):
        self.evaluate = evaluate
        self.evaluate_page = evaluate_page
        self.goo = GooActions(surface) if surface else None
        self.phase = "new"

    def call(self, name, args):
        if not isinstance(args, dict):
            raise RpcError(-32602, "arguments must be an object")
        goo = self.goo and name in ("goo_actions", "goo_act")
        try:
            if goo:
                return self.goo.discover(args) if name == "goo_actions" else self.goo.invoke(args)
            if not isinstance(name, str) or name not in TOOLS:
                raise RpcError(-32602, "Unknown tool")
            schema = TOOLS[name]["inputSchema"]
            key, = schema["required"]
            if key not in args or args.keys() - schema["properties"].keys():
                raise ValueError(f"{name} requires {key} and accepts these arguments: {', '.join(schema['properties'])}")
            value = args[key]
            validate_source(value)
            if name == "eden_eval":
                if value.lstrip().startswith(":"):
                    raise ValueError("Expected a Foil expression. Use eden_list or eden_inspect for navigation.")
                output = self.evaluate(value)
            else:
                if not value.startswith("/"):
                    raise ValueError("Expected an absolute Eden namespace path")
                command = ":ls" if name == "eden_list" else ":inspect"
                path = f'"{value}"' if any(c in value for c in " \t") else value
                source = f"{command} {path}"
                page = args.get("page", 0)
                validate_page(source, page)
                if page and self.evaluate_page is None:
                    raise ValueError("This evaluator supports only the first page")
                output = self.evaluate_page(source, page) if self.evaluate_page else self.evaluate(source)
            error = output.startswith("error: ")
        except (ValueError, OSError, RuntimeError, EOFError, subprocess.SubprocessError) as exc:
            if goo:
                return action_result({"error": str(exc)}, True)
            output, error = str(exc), True
        return {"content": [{"type": "text", "text": output}], "isError": error}

    def handle(self, message):
        if not isinstance(message, dict) or message.get("jsonrpc") != "2.0" or not isinstance(message.get("method"), str):
            return failure(None, -32600, "Invalid JSON-RPC request")
        method = message["method"]
        if "id" not in message:
            if method == "notifications/initialized" and self.phase == "negotiated":
                self.phase = "ready"
            return None
        request_id = message["id"]
        if type(request_id) not in (str, int):
            return failure(None, -32600, "Request id must be a string or integer")
        try:
            params = message.get("params", {})
            if not isinstance(params, dict):
                raise RpcError(-32602, "params must be an object")
            result = self.dispatch(method, params)
        except RpcError as exc:
            return failure(request_id, exc.code, str(exc))
        return {"jsonrpc": "2.0", "id": request_id, "result": result}

    def dispatch(self, method, params):
        if method == "ping":
            return {}
        if method == "initialize":
            if self.phase != "new":
                raise RpcError(-32600, "Already initialized")
            version = params.get("protocolVersion")
            info = params.get("clientInfo")
            if (not isinstance(version, str) or not isinstance(info, dict)
                    or not all(isinstance(info.get(k), str) for k in ("name", "version"))
                    or not isinstance(params.get("capabilities"), dict)):
                raise RpcError(-32602, "Expected protocolVersion, clientInfo and capabilities")
            self.phase = "negotiated"
            actions = "Use goo_actions on a record to discover controls and their inputs. " if self.goo else ""
            return {
                "protocolVersion": version if version in VERSIONS else VERSIONS[0],
                "capabilities": {"tools": {}},
                "serverInfo": {"name": "eden-repl", "version": "1.0"},
                "instructions": "Discover live records with eden_list and eden_inspect. "
                                + actions +
                                "Mounted Foil constructors and published hands are available in eden_eval.",
            }
        if self.phase != "ready":
            raise RpcError(-32002, "Initialize the MCP session first")
        if method == "tools/list":
            if "cursor" in params:
                raise RpcError(-32602, "Unknown tool list cursor")
            return {"tools": list(TOOLS.values()) + (GOO_TOOLS if self.goo else [])}
        if method == "tools/call":
            return self.call(params.get("name"), params.get("arguments", {}))
        raise RpcError(-32601, "Method not found")


def serve(evaluate, *, evaluate_page=None, surface=None, stdin=None, stdout=None):
    """Serve one stdio connection until EOF. Foil expressions are never retried."""
    reader = stdin if stdin is not None else sys.stdin.buffer
    writer = stdout if stdout is not None else sys.stdout.buffer
    session = Session(evaluate, evaluate_page, surface)
    while line := reader.readline(MAX_REQUEST + 1):
        if len(line) > MAX_REQUEST:
            while line and not line.endswith(b"\n"):
                line = reader.readline(MAX_REQUEST + 1)
            reply = failure(None, -32600, "Request exceeds the line size limit")
        else:
            try:
                message = json.loads(line.decode("utf-8"))
            except (ValueError, RecursionError):
                reply = failure(None, -32700, "Invalid JSON")
            else:
                reply = session.handle(message)
        if reply is not None:
            writer.write(json.dumps(reply, separators=(",", ":")).encode() + b"\n")
            writer.flush()

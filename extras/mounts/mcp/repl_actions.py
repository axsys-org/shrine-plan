"""Expose Goo's native action observations and receipts through one MCP session."""
from collections import OrderedDict
import hashlib
import json
import secrets


SPECS = [
    {"name": "goo_actions",
     "description": "Discover declared Goo controls on a record. Returns labels, inputs and a handle for each observed control.",
     "inputSchema": {"type": "object", "properties": {"path": {"type": "string", "description": "Absolute record path."}},
                     "required": ["path"], "additionalProperties": False},
     "annotations": {"readOnlyHint": True}},
    {"name": "goo_act",
     "description": "Invoke an observed control using its handle and advertised input fields. An exact retry reuses the receipt. Rediscover after a conflict.",
     "inputSchema": {"type": "object",
                     "properties": {"handle": {"type": "string", "description": "Handle returned by goo_actions on this connection."},
                                    "inputs": {"type": "object", "additionalProperties": {"type": "string"},
                                               "description": "Map each supplied field name to its wire value as shown by discovery."}},
                     "required": ["handle"], "additionalProperties": False},
     "annotations": {"readOnlyHint": False, "idempotentHint": True}},
]

GUARDS = {"target", "subject", "view", "control", "expected", "displayed", "publication"}


def result(value, error=False):
    return {"structuredContent": value, "content": [{"type": "text", "text": json.dumps(value, ensure_ascii=False)}],
            "isError": error}


def receipt_body(body):
    try:
        return json.loads(body)
    except ValueError:
        return body


class GooActions:
    def __init__(self, surface):
        self.surface = surface
        # Short handles retain only the fields needed to replay the native request.
        self.observations = OrderedDict()

    def discover(self, args):
        path = args.get("path")
        if (args.keys() != {"path"} or not isinstance(path, str) or not path.startswith("/")
                or any(c in path for c in "\x00\r\n")):
            raise ValueError("goo_actions needs an absolute record path")
        status, body = self.surface("/shrine/actions", {"target": path})
        if status != 200:
            return result({"status": status, "error": receipt_body(body)}, True)
        native = json.loads(body)
        if not isinstance(native, dict) or not isinstance(native.get("actions"), list):
            raise ValueError("Expected the Shrine action catalogue for this record")
        actions, observed = [], {}
        for descriptor in native["actions"]:
            if not isinstance(descriptor, dict) or not isinstance(descriptor.get("label"), str):
                raise ValueError("Malformed Goo control descriptor")
            fields = descriptor.get("fields")
            inputs = descriptor.get("inputs")
            if (not isinstance(fields, dict) or fields.keys() != GUARDS
                    or not all(isinstance(v, str) for v in fields.values())
                    or not isinstance(inputs, list)):
                raise ValueError("Malformed Goo control descriptor")
            names = set()
            for item in inputs:
                name = item.get("field") if isinstance(item, dict) else None
                if not isinstance(name, str) or not name.startswith("input:/"):
                    raise ValueError("Malformed Goo input descriptor")
                names.add(name)
            handle = secrets.token_urlsafe(16)
            observed[handle] = (fields, names)
            action = {k: v for k, v in descriptor.items() if k != "fields"}
            action.update(view=fields["view"], control=fields["control"], handle=handle)
            actions.append(action)
        self.observations.update(observed)
        while len(self.observations) > max(1024, len(observed)):
            self.observations.popitem(last=False)
        return result({"path": path, "actions": actions})

    def invoke(self, args):
        handle = args.get("handle")
        if args.keys() - {"handle", "inputs"} or not isinstance(handle, str) or not handle:
            raise ValueError("goo_act needs a discovered handle and optional inputs")
        if handle not in self.observations:
            raise ValueError("Unknown or expired action handle. Discover actions on this connection first.")
        fields, allowed = self.observations[handle]
        supplied = args.get("inputs", {})
        if not isinstance(supplied, dict) or any(not isinstance(v, str) for v in supplied.values()):
            raise ValueError("inputs must be an object of string values")
        if unknown := supplied.keys() - allowed:
            raise ValueError("Undeclared control input: " + ", ".join(sorted(unknown)))
        # Native receipt comparison includes the field order. Preserve one
        # invocation for identical input even when a client reorders JSON keys.
        ordered = dict(sorted(supplied.items()))
        intent = json.dumps([handle, ordered], separators=(",", ":")).encode()
        identity = "mcp-" + hashlib.sha256(intent).hexdigest()
        status, body = self.surface("/shrine/act", {**fields, **ordered, "invocation": identity})
        return result({"status": status, "invocation": identity, "receipt": receipt_body(body)}, status != 200)

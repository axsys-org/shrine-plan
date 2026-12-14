"""Check native Hello Grove session traces against the rendered Explorer oracle."""
import argparse
import json
from pathlib import Path


def read_trace(path):
    return [json.loads(line) for line in path.read_text().splitlines() if line.strip()]


def surfaces(frame):
    return [
        {"subject": s["bundle"]["snapshot"]["subject"], "view": s["bundle"]["view"],
         "context": s["bundle"]["context"], "selected": s["selected"],
         "display": s["bundle"]["display"], "controls": s["bundle"]["controls"]}
        for s in frame["surfaces"]
    ]


def prepared(surfaces_):
    # Owner IDs and journal watermarks belong to a particular session.
    # All row order, prepared geometry, node IDs and binding routes are portable.
    keys = ("subject", "view", "context", "selected", "display", "controls")
    return [{key: surface[key] for key in keys} for surface in surfaces_]


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def compare(oracle, native, reopened):
    checked = {}
    matched = {}

    def match(stage, frames, start):
        expected = prepared(oracle["stages"][stage]["surfaces"])
        for i in range(start, len(frames)):
            actual = prepared(surfaces(frames[i]))
            if actual == expected:
                checked[stage] = {"surfaces": len(actual), "nodes": sum(len(s["display"]["nodes"]) for s in actual),
                                  "controls": sum(len(s["controls"]) for s in actual)}
                matched[stage] = frames[i]
                return i + 1
        raise ValueError(f"{stage} did not match the Explorer prepared views, geometry, selection and bindings")

    pos = 0
    for stage in ("initial", "selected", "editing", "saved"):
        pos = match(stage, native, pos)
    match("reloaded", reopened, 0)
    # A native window restart must recreate the session. Re-selecting the
    # member must recover the saved value from a fresh preparation.
    require(any(not any(s["selected"] for s in frame["surfaces"]) for frame in reopened),
            "reopened session never showed its initial unselected list")
    require(not any(frame.get("action") for frame in native[:native.index(matched["editing"]) + 1]),
            "selection or local Edit dispatched a write")
    require(not any(frame.get("action") for frame in reopened), "reopening the window dispatched a write")

    writes = {action["form"]["invocation"]: action for frame in native if (action := frame.get("action"))}
    require(len(writes) == 1, "expected one native Save invocation")
    action = next(iter(writes.values()))
    other = oracle["save"]
    require(action["status"] == other["status"] == 200, "Save must return 200 in both hosts")
    expected_form = other["form"]
    for form in (expected_form, action["form"]):
        require(all(form.get(k) for k in ("subject", "target", "view", "control", "expected",
                                          "displayed", "publication", "invocation")), "missing action evidence")
    variable = {"expected", "displayed", "invocation"}
    require({k: v for k, v in expected_form.items() if k not in variable} ==
            {k: v for k, v in action["form"].items() if k not in variable}, "different save routes or inputs")
    snapshot = next(s["bundle"]["snapshot"] for s in matched["editing"]["surfaces"]
                    if s["bundle"]["view"] == action["form"]["view"])
    browser_editor = next(s for s in oracle["stages"]["editing"]["surfaces"] if s["view"] == expected_form["view"])
    for key in ("expected", "displayed", "publication"):
        require(action["form"][key] == snapshot[key], f"native save did not use the mounted {key}")
        require(expected_form[key] == browser_editor["snapshot"][key], f"Explorer save did not use the mounted {key}")
    require(action["form"]["invocation"] != expected_form["invocation"], "the two hosts reused an invocation ID")
    for form, receipt in ((expected_form, other["body"]), (action["form"], action["receipt"])):
        require(receipt["subject"] == form["target"], "receipt belongs to another record")
        for key in ("expected", "displayed"):
            require(int(receipt[key]) == int(form[key]) + 1, f"Save did not advance {key} once")
    for key in ("subject", "target", "life", "publication", "recipePublication"):
        require(action["receipt"][key] == other["body"][key], f"different receipt {key}")
    for stage in ("saved", "reloaded"):
        traces = (([s["bundle"]["snapshot"] for s in matched[stage]["surfaces"]], action["form"], action["receipt"]),
                  ([s["snapshot"] for s in oracle["stages"][stage]["surfaces"]], expected_form, other["body"]))
        for snapshots, form, receipt in traces:
            record = [s for s in snapshots if s["subject"] == form["target"]]
            require(record, f"{stage} did not present the written record")
            for snap in record:
                require(snap["expected"] == receipt["expected"], f"{stage} showed a different revision")
                require(form["invocation"] in snap["coveredOperationIds"],
                        f"{stage} did not observe the accepted operation")
    return {"stages": checked, "writesPerHost": 1, "saveStatus": action["status"], "target": action["form"]["target"],
            "acceptedRevisions": {"explorer": [expected_form["expected"], other["body"]["expected"]],
                                  "petafab": [action["form"]["expected"], action["receipt"]["expected"]]},
            "inputs": {k: v for k, v in action["form"].items() if k.startswith("input:")}}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("explorer", type=Path)
    parser.add_argument("native", type=Path)
    parser.add_argument("reopened", type=Path)
    args = parser.parse_args()
    print(json.dumps(compare(json.loads(args.explorer.read_text()), read_trace(args.native),
                             read_trace(args.reopened)), indent=2))

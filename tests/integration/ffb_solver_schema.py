"""FFB-02: solver records, session events and schema-2 frames against their JSON schemas.

Runs `rd_ffb_solver_tests records FIXTURES` twice, requires identical output, validates each record with
a strict subset of JSON Schema 2020-12 and recomputes the X-08 budget semantics exactly. Offline only.
"""
import json
import math
from pathlib import Path
import subprocess
import sys

if not __debug__:
    raise RuntimeError("assertions required")

exe, fixtures, schemas = sys.argv[1], sys.argv[2], Path(sys.argv[3])
KEYWORDS = {"$schema", "title", "type", "required", "properties", "additionalProperties", "prefixItems",
            "items", "minItems", "maxItems", "const", "enum", "minimum", "maximum"}


def is_type(value, name):
    if name == "integer":
        return isinstance(value, int) and not isinstance(value, bool)
    if name == "number":
        return isinstance(value, (int, float)) and not isinstance(value, bool)
    return {"object": dict, "array": list, "string": str, "null": type(None)}[name] is type(value)


def check(node, value, path):
    assert not set(node) - KEYWORDS, (path, set(node) - KEYWORDS)
    if "type" in node:
        types = node["type"] if isinstance(node["type"], list) else [node["type"]]
        assert any(is_type(value, t) for t in types), (path, value, types)
    if "const" in node:
        assert value == node["const"] and type(value) is type(node["const"]), (path, value)
    if "enum" in node:
        assert value in node["enum"], (path, value)
    if "minimum" in node:
        assert value >= node["minimum"], (path, value)
    if "maximum" in node:
        assert value <= node["maximum"], (path, value)
    if isinstance(value, dict):
        for key in node.get("required", []):
            assert key in value, (path, key)
        props = node.get("properties", {})
        if node.get("additionalProperties") is False:
            assert set(value) <= set(props), (path, set(value) - set(props))
        for key, item in value.items():
            if key in props:
                check(props[key], item, f"{path}.{key}")
    if isinstance(value, list):
        assert node.get("minItems", 0) <= len(value) <= node.get("maxItems", len(value)), path
        prefix = node.get("prefixItems", [])
        for i, item in enumerate(value):
            if i < len(prefix):
                check(prefix[i], item, f"{path}[{i}]")
            elif "items" in node:
                check(node["items"], item, f"{path}[{i}]")


def load(name):
    return json.loads((schemas / name).read_text(encoding="utf8"))


def reject(token):
    raise ValueError("non-finite constant " + token)


def run():
    p = subprocess.run([exe, "records", fixtures], capture_output=True, text=True, timeout=120)
    print(subprocess.list2cmdline([exe, "records", fixtures]), "exit", p.returncode, p.stderr.strip())
    assert p.returncode == 0, p.stderr
    return p.stdout


first, second = run(), run()
assert first == second, "records are not deterministic within one build"
solver, event, frame = load("ffb-solver-v1.schema.json"), load("ffb-event-v1.schema.json"), load("ffb-frame-v2.schema.json")
counts = {"SOLVER": 0, "EVENT": 0, "FRAME": 0}
for line in first.splitlines():
    tag, _, text = line.partition(" ")
    if tag not in counts:
        continue
    record = json.loads(text, parse_constant=reject)
    counts[tag] += 1
    if tag == "SOLVER":
        check(solver, record, "solver")
        assert list(record) == ["solver", "rim", "terms", "total", "fault"]
        total = 0.0
        assert [t[0] for t in record["terms"]] == [3, 4, 5, 6]
        for ident, enabled, raw, limited, clip, clipped, budget in record["terms"]:
            assert all(math.isfinite(v) for v in (raw, limited, clip, budget))
            if not enabled:
                assert raw == limited == clip == 0 and clipped == 0
                continue
            assert limited == min(max(raw, -budget), budget), (ident, raw, limited, budget)
            assert clip == raw - limited and clipped == (raw != limited)
            total += limited
        assert record["total"] == total and abs(total) <= 1
    elif tag == "EVENT":
        check(event, record, "event")
        assert list(record) == ["event", "epoch", "config", "fault", "mode"]
    else:
        check(frame, record, "frame")
        assert record["header"][8] == 1 << record["fault"] and record["fault"] == 32 and record["mode"] == 3
    print(tag, "PASS", text[:96])
assert counts == {"SOLVER": 10, "EVENT": 3, "FRAME": 1}, counts
print("validated", counts)

"""FFB-01-AUDIT: diagnostics records in every state against schemas/ffb-frame-v2.schema.json.

Runs `rd_ffb_tests records FIXTURES` twice, requires identical output, then validates every record
with a strict subset of JSON Schema 2020-12 (the keywords the schema uses) plus semantic checks:
member order, finite numbers, reason mask versus fault code, state coverage. Offline only.
"""
import json
import math
import subprocess
import sys

if not __debug__:
    raise RuntimeError("assertions required")

exe, fixtures, schema_path = sys.argv[1:4]
with open(schema_path, encoding="utf8") as f:
    schema = json.load(f)
KEYWORDS = {"$schema", "title", "type", "required", "properties", "additionalProperties", "prefixItems",
            "items", "minItems", "maxItems", "const", "enum", "minimum", "maximum"}


def is_type(value, name):
    if name == "integer":
        return isinstance(value, int) and not isinstance(value, bool)
    if name == "number":
        return isinstance(value, (int, float)) and not isinstance(value, bool)
    return {"object": dict, "array": list, "string": str, "null": type(None)}[name] is type(value)


def check(node, value, path):
    unknown = set(node) - KEYWORDS
    assert not unknown, (path, unknown)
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
        if "minItems" in node:
            assert len(value) >= node["minItems"], path
        if "maxItems" in node:
            assert len(value) <= node["maxItems"], path
        prefix = node.get("prefixItems", [])
        for i, item in enumerate(value):
            if i < len(prefix):
                check(prefix[i], item, f"{path}[{i}]")
            elif "items" in node:
                check(node["items"], item, f"{path}[{i}]")


def reject_constant(token):
    raise ValueError("non-finite JSON constant " + token)


def run():
    p = subprocess.run([exe, "records", fixtures], capture_output=True, text=True, timeout=60)
    print(subprocess.list2cmdline([exe, "records", fixtures]), "exit", p.returncode, p.stderr.strip())
    assert p.returncode == 0, p.stderr
    return p.stdout


first, second = run(), run()
assert first == second, "records are not deterministic within one build"
order = list(schema["required"]) + ["requested_nm", "normalized_demand"]
modes, domains, states = set(), set(), []
for line in first.splitlines():
    if not line.startswith("RECORD "):
        continue
    _, state, text = line.split(" ", 2)
    record = json.loads(text, parse_constant=reject_constant)
    check(schema, record, state)
    keys = list(record)
    assert keys == [k for k in order if k in record], (state, keys)
    for value in (record["limited"], record["target"], record["post_gain"]):
        assert value is None or math.isfinite(value), state
    fault, reasons = record["fault"], record["header"][8]
    assert reasons == (0 if fault == 0 else 1 << fault), (state, fault, reasons)
    assert (record["mode"] == 2) == state.startswith("active"), state
    assert (record["mode"] == 3) == state.startswith(("fault", "reload")), state
    assert record["zero"][0] == (record["limited"] == 0), state
    modes.add(record["mode"])
    domains.add(record["domain"])
    states.append(state)
    print(state, "schema and semantics PASS")
assert modes == {1, 2, 3, 4} and domains == {"NM", "NORMALIZED"}, (modes, domains)
assert len(states) == 10 and len(set(states)) == 10, states
print("validated", len(states), "records, modes", sorted(modes), "domains", sorted(domains))

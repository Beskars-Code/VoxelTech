"""Exercise accepted terrain authority, atomicity and edit-preservation checks on a disposable database."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--database", required=True)
parser.add_argument("--output", type=Path, required=True)
options = parser.parse_args()
if not options.database.startswith("voxeltech-bench-"):
    parser.error("a disposable voxeltech-bench-* database is required")
checks = []


def command(verb, *arguments, anonymous=False):
    args = ["spacetime", verb, "--no-config", "--server", "http://127.0.0.1:3000"]
    if anonymous:
        args.append("--anonymous")
    if verb == "sql":
        args += ["--format", "json"]
    args += [options.database, *arguments]
    return subprocess.run(args, capture_output=True, text=True)


def column_name(column):
    name = column["name"]
    return name["some"] if isinstance(name, dict) else name


def decode_rows(table):
    data = table["rows"]
    if not data or isinstance(data[0], dict):
        return data
    header = table.get("header") or table.get("schema", {}).get("elements")
    names = [column_name(column) for column in header]
    return [dict(zip(names, row)) for row in data]


def rows(query):
    result = command("sql", query)
    if result.returncode:
        raise RuntimeError(result.stderr or result.stdout)
    tables = json.loads(result.stdout)
    table = tables[0] if isinstance(tables, list) else tables
    return decode_rows(table)


def call(reducer, *arguments, anonymous=False):
    return command("call", reducer, *(json.dumps(arg, separators=(",", ":")) for arg in arguments), anonymous=anonymous)


def require_call(reducer, *arguments):
    result = call(reducer, *arguments)
    if result.returncode:
        raise RuntimeError(f"{reducer}: {result.stderr or result.stdout}")


def section_state():
    data = rows(f"SELECT * FROM section WHERE world_id = {world_id} AND chunk_x = 128 AND chunk_z = 128")
    data.sort(key=lambda row: row["level"])
    return data, hashlib.sha256(json.dumps(data, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def refused(label, seed_value, sections, message, anonymous=False, x=128):
    before = section_state()[1]
    result = call("submit_sections", world_id, seed_value, x, 128, sections, anonymous=anonymous)
    output = result.stdout + result.stderr
    if result.returncode == 0 or message not in output or section_state()[1] != before:
        raise AssertionError(f"{label}: expected refusal without changed rows, got {result.returncode}: {output}")
    checks.append({"check": label, "exit_code": result.returncode, "state_sha256": before, "message": output.strip()})


world = rows("SELECT * FROM world")[0]
world_id, seed = world["id"], world["seed"]
if section_state()[0]:
    raise RuntimeError("validation fixture column (128,128) must be empty; use a fresh disposable fixture")
palette = rows("SELECT * FROM block_palette")
stone = next(row["number"] for row in palette if row["variant"] == "voxeltech:stone")
blocks = [stone] * 3375
valid = [0, blocks, []]
require_call("submit_sections", world_id, seed, 128, 128, [valid])
refused("owner enforced", seed, [valid], "only the server owner", anonymous=True)
refused("stale seed refused", seed ^ 1, [valid], "made for seed")
refused("invalid palette refused", seed, [[0, [max(row["number"] for row in palette) + 1] * 3375, []]], "not in the palette")
refused("malformed length refused", seed, [[0, [stone], []]], "3375 blocks")
refused("later failure rolls back earlier section", seed, [[0, [0] * 3375, []], [1, [stone], []]], "3375 blocks")
refused("outside world refused", seed, [valid], "outside", x=2147483647)

require_call("set_spawn", world_id, seed, 0, 0)
require_call("report_location", world_id, 0.5, 30.0, 0.5, 0)
require_call("send_chat", "/setblock 1921 1 1921 sand")
edited, edited_hash = section_state()
if not edited or not edited[0]["edited"]:
    raise AssertionError("production /setblock did not mark the section edited")
require_call("submit_sections", world_id, seed, 128, 128, [valid])
if section_state()[1] != edited_hash:
    raise AssertionError("generation replaced edited section data or its row ID")
checks.append({"check": "edited bytes and row ID preserved", "state_sha256": edited_hash, "id": edited[0]["id"]})
options.output.write_text(json.dumps(checks, indent=2), encoding="utf-8")
print(f"Verified {len(checks)} disposable database checks: {options.output}")

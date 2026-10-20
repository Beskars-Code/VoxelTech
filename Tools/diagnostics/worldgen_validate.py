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


def varint(value):
    out = bytearray()
    while value >= 0x80:
        out.append((value & 0x7F) | 0x80)
        value >>= 7
    out.append(value)
    return out


def pack(blocks):
    """The packing `crates/sections` makes: format 1, the palette, then runs of palette indices."""
    palette, runs = [], []
    for block in blocks:
        if block not in palette:
            palette.append(block)
        index = palette.index(block)
        if runs and runs[-1][1] == index:
            runs[-1][0] += 1
        else:
            runs.append([1, index])
    out = bytearray([1]) + varint(len(palette))
    for entry in palette:
        out += varint(entry)
    for length, index in runs:
        out += varint(length) + varint(index)
    return list(out)


def column(x, sections):
    return {"chunk_x": x, "chunk_z": 128, "sections": [{"level": level, "packed": packed, "parts": []} for level, packed in sections]}


def section_state():
    """Column (128, 128) in both tables: edited sections in `section`, generated ones packed in `generated_section`."""
    where = f"world_id = {world_id} AND chunk_x = 128 AND chunk_z = 128"
    edited = rows(f"SELECT * FROM section WHERE {where}")
    generated = rows(f"SELECT * FROM generated_section WHERE {where}")
    data = sorted(edited, key=lambda row: row["level"]), sorted(generated, key=lambda row: row["level"])
    return data, hashlib.sha256(json.dumps(data, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def refused(label, seed_value, columns, message, anonymous=False):
    before = section_state()[1]
    result = call("submit_columns", world_id, seed_value, columns, anonymous=anonymous)
    output = result.stdout + result.stderr
    if result.returncode == 0 or message not in output or section_state()[1] != before:
        raise AssertionError(f"{label}: expected refusal without changed rows, got {result.returncode}: {output}")
    checks.append({"check": label, "exit_code": result.returncode, "state_sha256": before, "message": output.strip()})


world = rows("SELECT * FROM world")[0]
world_id, seed = world["id"], world["seed"]
if any(section_state()[0]):
    raise RuntimeError("validation fixture column (128,128) must be empty; use a fresh disposable fixture")
palette = rows("SELECT * FROM block_palette")
stone = next(row["number"] for row in palette if row["variant"] == "voxeltech:stone")
valid = (0, pack([stone] * 3375))
require_call("submit_columns", world_id, seed, [column(128, [valid])])
refused("owner enforced", seed, [column(128, [valid])], "only the server owner", anonymous=True)
refused("stale seed refused", seed ^ 1, [column(128, [valid])], "made for seed")
refused("invalid palette refused", seed, [column(128, [(0, pack([max(row["number"] for row in palette) + 1] * 3375))])], "not in the palette")
refused("malformed length refused", seed, [column(128, [(0, pack([stone]))])], "3375 blocks")
refused("damaged packing refused", seed, [column(128, [(0, [1, 1, 147, 175, 26, 0])])], "level 0")
refused("later column rolls back earlier column", seed, [column(128, [(0, pack([0] * 3375))]), column(129, [(1, pack([stone]))])], "3375 blocks")
refused("outside world refused", seed, [column(2147483647, [valid])], "outside")
refused("too many columns refused", seed, [column(128, [valid])] * 65, "at most 64 columns")

require_call("set_spawn", world_id, seed, 0, 0)
require_call("report_location", world_id, 0.5, 30.0, 0.5, 0)
require_call("send_chat", "/setblock 1921 1 1921 sand")
(edited, generated), edited_hash = section_state()
if not edited or not edited[0]["edited"] or generated:
    raise AssertionError("production /setblock did not move the packed section into an edited one")
sand = next(row["number"] for row in palette if row["variant"] == "voxeltech:sand")
if sorted(set(edited[0]["blocks"])) != sorted({stone, sand}) or edited[0]["blocks"].count(sand) != 1:
    raise AssertionError("the edited section did not keep the generated blocks around the change")
checks.append({"check": "edit copies the packed section and changes one block", "state_sha256": edited_hash})
require_call("submit_columns", world_id, seed, [column(128, [valid])])
if section_state()[1] != edited_hash:
    raise AssertionError("generation replaced edited section data or its row ID")
checks.append({"check": "edited bytes and row ID preserved", "state_sha256": edited_hash, "id": edited[0]["id"]})
options.output.write_text(json.dumps(checks, indent=2), encoding="utf-8")
print(f"Verified {len(checks)} disposable database checks: {options.output}")

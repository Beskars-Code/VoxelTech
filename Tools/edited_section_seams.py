"""Compares the ground inside sections players edited with the ground the generator makes there now.

After `worldgen --rebuild` with a changed terrain, the edited sections keep the old ground while every other
section is generated anew, so their edges can show steps. For each edited chunk column this prints the old
ground's top (the highest solid block in its edited sections) and the new one (`worldview --column`), at the
chunk's middle column. Run it from the project root with the server running:

    python -I Tools\\edited_section_seams.py --seed 7392935333446433019

Water and plants count as ground here, so a pond reads as its surface.
"""

import argparse
import json
import re
import subprocess
from collections import defaultdict
from pathlib import Path

SIDE = 15
AIR = 0


def edited_sections():
    out = subprocess.run(
        ["spacetime", "sql", "--server", "local", "--format", "json", "voxeltech",
         "SELECT chunk_x, chunk_z, level, blocks FROM section WHERE edited = true"],
        capture_output=True, text=True, check=True).stdout
    rows = json.loads(out)[0]["rows"]
    return [(int(cx), int(cz), int(level), blocks) for cx, cz, level, blocks in rows]


def old_top(sections, local_x, local_z):
    """The highest solid block of one column across a chunk's edited sections, or None if they are all air there."""
    top = None
    for level, blocks in sections:
        for y in range(SIDE - 1, -1, -1):
            if blocks[local_x + SIDE * (local_z + SIDE * y)] != AIR:
                height = level * SIDE + y
                top = height if top is None else max(top, height)
                break
    return top


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--seed", required=True)
    args = parser.parse_args()
    by_chunk = defaultdict(list)
    for cx, cz, level, blocks in edited_sections():
        by_chunk[(cx, cz)].append((level, blocks))
    middle = SIDE // 2
    columns = {key: (key[0] * SIDE + middle, key[1] * SIDE + middle) for key in by_chunk}
    project = Path(__file__).resolve().parent.parent
    worldview = str(project / "crates" / "target" / "release" / "worldview.exe")
    command = [worldview, "--seed", args.seed, "--out", str(project / "Saved" / "Diagnostics" / "seams_view")]
    for x, z in columns.values():
        command += ["--column", f"{x},{z}"]
    printed = subprocess.run(command, capture_output=True, text=True, check=True).stdout
    new_tops = {}
    for line in printed.splitlines():
        found = re.match(r"(-?\d+), (-?\d+): top block y=(-?\d+)", line)
        if found:
            new_tops[(int(found[1]), int(found[2]))] = int(found[3])
    for key in sorted(by_chunk):
        levels = sorted(level for level, _ in by_chunk[key])
        x, z = columns[key]
        old = old_top(by_chunk[key], middle, middle)
        new = new_tops.get((x, z))
        span = f"y {levels[0] * SIDE}-{levels[-1] * SIDE + SIDE - 1}"
        old_text = "all air" if old is None else str(old)
        step = "" if old is None or new is None else f"  step {new - old:+d}"
        print(f"chunk {key[0]:>4},{key[1]:>4} ({x:>5},{z:>5}) edited {span}: old top {old_text}, new top {new}{step}")


if __name__ == "__main__":
    main()

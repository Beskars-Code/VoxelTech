"""Prints the GPU passes from the last ProfileGPU table in an Unreal log, slowest first.

The playtest (-VoxelPlaytest) runs ProfileGPU once and writes the table to its log.
Usage: python Tools/diagnostics/read_gpu_profile.py Saved/Logs/Playtest.log [minimum ms, default 0.2]
"""
import re
import sys

ROW = re.compile(r"([\d.]+) ms ┃ *(\d+) │ *(\d+) │ *(\d+) │ *(\d+) │ *([\d.]+)% ┊[^│]*│ *([\d.]+) ms ┃( *)(.*?) *┃")


def main(path, minimum):
    lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
    starts = [index for index, line in enumerate(lines) if "<root>" in line and " ms ┃" in line]
    if not starts:
        sys.exit(f"no ProfileGPU table in {path}")
    rows = []
    for line in lines[starts[-1]:]:
        match = ROW.search(line)
        if not match:
            if rows and "┃" not in line:
                break
            continue
        inclusive, depth, name = float(match.group(7)), len(match.group(8)) // 3, match.group(9)
        rows.append((inclusive, depth, name, int(match.group(4))))
    for inclusive, depth, name, primitives in rows:
        if inclusive >= minimum:
            print(f"{inclusive:7.3f} ms  {primitives:>9} prims  {'  ' * depth}{name}")


if __name__ == "__main__":
    main(sys.argv[1], float(sys.argv[2]) if len(sys.argv) > 2 else 0.2)

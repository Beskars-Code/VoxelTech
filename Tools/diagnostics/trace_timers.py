"""Per-frame cost of named CPU timers over the end of an exported trace.

    python -I Tools/diagnostics/trace_timers.py <export folder> [--seconds 8] [--match Horizon,VoxelLight]

Reads events.csv from a Tools/diagnostics/export_trace.ps1 export and prints, for every timer whose name contains one of
the --match words (all timers when none is given), how often it ran in the last --seconds of the trace and its median,
mean and longest duration, and its total time per frame (frames counted by the "Frame" timer), slowest first. Use it to
see what holds up the game thread in a capture taken with -trace=cpu,frame -statnamedevents.
"""

import argparse
import collections
import csv
import statistics
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("export")
    parser.add_argument("--seconds", type=float, default=8.0)
    parser.add_argument("--match", default="")
    parser.add_argument("--top", type=int, default=25)
    args = parser.parse_args()
    rows = list(csv.DictReader(open(Path(args.export) / "events.csv", encoding="utf-8")))
    end = max(float(row["EndTime"]) for row in rows)
    start = end - args.seconds
    words = [word for word in args.match.split(",") if word]
    durations = collections.defaultdict(list)
    for row in rows:
        if float(row["StartTime"]) < start:
            continue
        name = row["TimerName"]
        if name == "Frame" or not words or any(word in name for word in words):
            durations[name].append((float(row["EndTime"]) - float(row["StartTime"])) * 1000.0)
    frames = max(len(durations.get("Frame", [])), 1)
    print(f"last {args.seconds:.0f} s, {frames} frames")
    ranked = sorted(durations.items(), key=lambda item: -sum(item[1]))
    for name, times in ranked[:args.top]:
        print(f"{sum(times) / frames:8.2f} ms/frame  med {statistics.median(times):7.2f}  avg {statistics.mean(times):7.2f}"
              f"  max {max(times):7.2f}  x{len(times):6d}  {name}")


if __name__ == "__main__":
    main()

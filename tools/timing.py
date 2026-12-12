"""Measure Azahar display updates and video PTS separately. No time interpolation."""
import argparse
from bisect import bisect_left
import csv
from math import isfinite
from pathlib import Path
import re
import sys

STATUS = re.compile(r"Recording\s+(\d+)\s+Speed:\s*(\d+)%\s*/\s*100%\s+App:\s*(\d+)\s*FPS")
COLUMNS = ("start_s", "end_s", "recording_counter", "speed_pct", "game_fps",
           "video_frames", "max_video_gap_ms", "flags")


def strips(raw, out, times):
    """Reduce 4 Hz gray8 crops to changed status strips for Vision."""
    threshold = bytes(int(i >= 135) for i in range(256))
    last = None
    index = 0
    while pixels := raw.read(950 * 64):
        if len(pixels) != 950 * 64:
            raise ValueError("partial status strip")
        mask = int.from_bytes(pixels.translate(threshold), "little")
        if last is None or (mask ^ last).bit_count() > 190:
            out.write(pixels)
            print(index / 4, file=times)
            last = mask
        index += 1


def parse(line):
    m = STATUS.search(line)
    return tuple(map(int, m.groups())) if m else None


def intervals(pts, changes, readings):
    if not readings or len(changes) != len(readings):
        raise ValueError("one OCR line per changed status required")
    for series in (pts, changes):
        if (not series or not all(isfinite(x) and x >= 0 for x in series)
                or any(a >= b for a, b in zip(series, series[1:]))):
            raise ValueError("expected ordered, nonnegative timestamps")
    if changes[-1] > pts[-1] + .25:
        raise ValueError("status timeline longer than recording")
    previous = None
    start = 0.
    # Each readout describes the preceding interval. Never extrapolate either end.
    for end, reading in zip(changes + [pts[-1]], readings + [None]):
        if end <= start:
            previous = reading
            continue
        flags = []
        lo, hi = bisect_left(pts, start), bisect_left(pts, end)
        if end == pts[-1]:
            hi = len(pts)
        window = pts[max(0, lo-1):hi+1]
        gap = max((b-a for a,b in zip(window,window[1:])), default=0.)
        if gap > .1 or hi == lo:
            flags.append("capture_gap")
        if not previous or not reading:
            flags.append("unknown")
        if not .75 <= end-start <= 1.25:
            flags.append("stale")
        if reading:
            counter, speed, fps = reading
            if previous and abs(counter - previous[0] - .60*speed) > 6:
                flags.append("counter_gap")
            if speed < 98:
                flags.append("slow")
            if speed > 102:
                flags.append("fast")
            if not 28 <= fps <= 32:
                flags.append("game_cadence")
        yield (start,end,*(reading or ("","","")),hi-lo,round(gap*1000,3),
               "|".join(flags) or "review")
        start, previous = end, reading


def analyze(root, output=None):
    def seconds(name):
        return [float(t) for t in (root/name).read_text().splitlines() if t.strip()]
    pts = seconds("video_pts.txt")
    changes = seconds("changes.txt")
    readings = [parse(line) for line in (root/"readings.txt").read_text().splitlines()]
    rows = list(intervals(pts,changes,readings))
    with ((output or root)/"timing.csv").open("w",newline="") as out:
        writer = csv.writer(out)
        writer.writerow(COLUMNS)
        writer.writerows(rows)
    print(len(pts),"video frames,",len(readings),"overlay samples")
    for flag in ("review","unknown","capture_gap","stale","counter_gap","slow","fast","game_cadence"):
        print(flag,round(sum(r[1]-r[0] for r in rows if flag in r[-1].split("|")),2),"s")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action",choices=("strips","analyze"))
    parser.add_argument("folder",type=Path)
    args = parser.parse_args()
    if args.action == "strips":
        with (args.folder/"changes.txt").open("w") as times:
            strips(sys.stdin.buffer,sys.stdout.buffer,times)
    else:
        analyze(args.folder)

"""Count stage geometry per archive, preserving repeated model occurrences."""
from collections import Counter
import csv
from pathlib import Path
from struct import unpack_from
import sys
from card import check_image, files, members


def report(fp, out):
    check_image(fp)
    results = []
    all_layouts = set()
    for arc in files(fp):
        if not arc.name.startswith("archive/model/stage/") or arc.ext != ".arc":
            continue
        row = Counter(archive_bytes=arc.size)
        for entry, _, data in members(arc, fp):
            if data[:4] == b"TEX\0":
                row["texture_records"] += 1
            if data[:4] != b"MOD\0":
                continue
            version, bones, batches, _, vertices, _, triangles = unpack_from("<4H3I", data, 4)
            if version != 230:
                raise ValueError(f"unrecognized model {entry.name}")
            row["models"] += 1
            row["with_bones"] += bool(bones)
            row["vertices"] += vertices
            row["header_triangles"] += triangles
            row["batches"] += batches
            records = unpack_from("<I", data, 52)[0]
            for p in range(records, records + 48*batches, 48):
                key = f"{unpack_from('<I', data, p+20)[0]:08x}_{data[p+10]}B"
                all_layouts.add(key)
                row[key] += 1
        results.append((arc.name, row))
    columns = ["archive_bytes", "models", "with_bones", "vertices", "header_triangles",
               "texture_records", "batches", *sorted(all_layouts)]
    writer = csv.writer(out, lineterminator="\n")
    writer.writerow(["archive", *columns])
    for name, row in sorted(results):
        writer.writerow([name, *(row[k] for k in columns)])


if __name__ == "__main__":
    with Path(sys.argv[1]).open("rb") as fp:
        report(fp, sys.stdout)

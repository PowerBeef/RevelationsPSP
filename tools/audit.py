"""Validate input and measure physical files and logical ARC entries separately."""
from collections import Counter
import json
from pathlib import Path
import sys
from card import SHA256, check_image, files, members


def audit(fp):
    check_image(fp)
    assets = list(files(fp))
    counts, sizes, kinds, formats, channels = [Counter() for _ in range(5)]
    total = compressed = stages = 0
    largest = max((f for f in assets if f.ext == ".arc"), key=lambda f: f.size)
    for f in assets:
        counts[f.ext] += 1
        sizes[f.ext] += f.size
        if f.ext == ".arc":
            raw = f.read(fp, 12)[8]
            stages += f.name.startswith("archive/model/stage/")
            for entry, kind, data in members(f, fp):
                compressed += not raw
                kinds[f"{kind:08x}"] += 1
                total += len(data)
                if data[:4] == b"TEX\0":
                    formats[data[13]] += 1
        if f.ext == ".mca":
            h = f.read(fp, 20)
            channels[f"{h[:4].decode()} {h[8]}ch {int.from_bytes(h[16:20], 'little')}Hz"] += 1
    return dict(sha256=SHA256, files=len(assets), file_bytes=sum(sizes.values()),
                extensions={k: dict(files=v, bytes=sizes[k]) for k, v in counts.most_common()},
                largest_arc=vars(largest), stage_archives=stages, arc_entries=sum(kinds.values()),
                arc_inflated_bytes=total, zlib_entries=compressed, arc_types=kinds,
                arc_tex_format_bytes=formats, loose_mca_headers=channels)


if __name__ == "__main__":
    with Path(sys.argv[1]).open("rb") as fp:
        print(json.dumps(audit(fp), indent=2, sort_keys=True))

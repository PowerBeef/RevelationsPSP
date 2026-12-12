"""Probe MOFLEX video and compare nominal durations to same-ID event audio."""
from collections import Counter
from fractions import Fraction
import json
from pathlib import Path
from struct import unpack_from
from subprocess import run, PIPE
import sys
from tempfile import TemporaryDirectory
from card import check_image, files


def probe(fp, full=False):
    check_image(fp)
    signatures, audio_counts = Counter(), Counter()
    problems = []
    tested = decoded = 0
    durations = []
    assets = {f.name: f for f in files(fp)}
    # A file input matters. On FFmpeg 9.1 pipe input cut short 32_090_0.
    with TemporaryDirectory() as tmp:
        source = Path(tmp) / "clip.moflex"
        for f in assets.values():
            if f.ext != ".moflex":
                continue
            source.write_bytes(f.read(fp))
            tested += 1
            args = ["-v", "error", "-f", "moflex"]
            info = run(["ffprobe", *args, "-show_entries",
                        "stream=codec_name,width,height,r_frame_rate,channels,sample_rate",
                        "-of", "json", source], stdout=PIPE, stderr=PIPE)
            if info.returncode or info.stderr:
                problems.append(f.name)
                continue
            streams = json.loads(info.stdout)["streams"]
            signatures[json.dumps(streams, sort_keys=True)] += 1
            limit = [] if full else ["-frames:v", "4"]
            frames = run(["ffmpeg", "-xerror", *args, "-i", source, "-map", "0:v:0",
                          *limit, "-fps_mode", "passthrough", "-f", "framecrc", "-"],
                         stdout=PIPE, stderr=PIPE)
            count = sum(x.startswith(b"0,") for x in frames.stdout.splitlines())
            decoded += count
            if frames.returncode or frames.stderr or count < 4:
                problems.append(f.name)
                continue
            clip = Path(f.name).stem
            langs = {}
            for lang in ("ENG", "ESP", "FRA", "GER", "ITA", "JPN", "COMMON"):
                audio = assets.get(f"sound/stream/event/{lang}/{clip}_{lang}.mca")
                if audio:
                    samples, rate = unpack_from("<II", audio.read(fp, 20), 12)
                    langs[lang] = round(samples/rate, 3)
            audio_counts[len(langs)] += 1
            if full:
                seconds = round(count/float(Fraction(streams[0]["r_frame_rate"])), 3)
                durations.append(dict(id=clip, frames=count, nominal_sec=seconds, mca_sec=langs))
    return dict(tested=tested, full=full, decoded_frames=decoded, errors=problems,
                groups=[dict(files=n, streams=json.loads(s)) for s,n in signatures.most_common()],
                same_id_event_tracks=audio_counts, clips=durations)


if __name__ == "__main__":
    with Path(sys.argv[1]).open("rb") as fp:
        print(json.dumps(probe(fp, "--full" in sys.argv[2:]), indent=2))

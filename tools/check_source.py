"""Check the actual Git blobs before committing or pushing this source-only project."""
import argparse
from pathlib import Path
import re
import subprocess
import sys


EXACT = {
    ".gitignore", ".githooks/pre-commit", ".githooks/pre-push",
    "AGENTS.md", "Makefile", "README.md",
    "docs/inventory.json", "docs/movies.json", "docs/stages.csv", "docs/take.csv",
    "runtime/episode/action_inputs.inc", "runtime/episode/grab_inputs.inc",
    "runtime/episode/motions.inc", "runtime/episode/sounds.inc",
}
SOURCE = re.compile(
    r"(?:docs/[\w-]+\.md|runtime/(?:episode/)?[\w-]+\.(?:c|h|mk)|"
    r"tests/[\w-]+\.(?:py|c|h)|tools/[\w-]+\.(?:py|c|swift|html))", re.ASCII)
MAX_BYTES = 256 * 1024
# Catch accidental exports such as an image in HTML or a C byte array.
ENCODED = re.compile(
    rb"data:[^,\s]{0,120};base64,|[a-z0-9+/]{128,}|(?:\\x[0-9a-f]{2}){16}|"
    rb"(?:0x[0-9a-f]{2}\s*,\s*){32}|(?:^[a-z0-9+/]{60,}\r?\n){3}", re.I | re.M)


def git(*args, data=None):
    return subprocess.check_output(["git", "--no-replace-objects", *args], input=data)


def check_text(path, content):
    try:
        content.decode("utf-8")
    except UnicodeDecodeError:
        raise ValueError(f"{path!r} is not UTF-8 text") from None
    if re.search(rb"[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]", content):
        raise ValueError(f"{path!r} contains binary data")
    if content.startswith(b"version https://git-lfs.github.com/spec/") or ENCODED.search(content):
        raise ValueError(f"{path!r} contains a large encoded block or Git LFS pointer")


def collect(entries, blobs):
    # Both ls-files --stage and ls-tree use MODE ... OBJECT ... TAB PATH NUL.
    for entry in entries.split(b"\0"):
        if not entry:
            continue
        header, raw_path = entry.split(b"\t", 1)
        mode, middle, last = header.split()
        path = raw_path.decode("utf-8")
        if mode not in (b"100644", b"100755") or (middle != b"blob" and last != b"0"):
            raise ValueError(f"{path!r} is not a resolved regular file")
        if path not in EXACT and not SOURCE.fullmatch(path):
            raise ValueError(f"{path!r} is outside the reviewed source paths")
        oid = last if middle == b"blob" else middle
        blobs[oid] = path


def check_blobs(blobs):
    # Check sizes before asking Git to materialize a potentially multi-GiB file.
    ids = list(blobs)
    total = 0
    for start in range(0, len(ids), 64):
        group = ids[start:start+64]
        request = b"".join(oid + b"\n" for oid in group)
        headers = git("cat-file", "--batch-check", data=request).splitlines()
        for oid, header in zip(group, headers, strict=True):
            actual, kind, length = header.split()
            if actual != oid or kind != b"blob" or int(length) > MAX_BYTES:
                raise ValueError(f"{blobs[oid]!r} is missing or exceeds {MAX_BYTES} bytes")
        batch = git("cat-file", "--batch", data=request)
        offset = 0
        for oid, header in zip(group, headers, strict=True):
            if not batch.startswith(header + b"\n", offset):
                raise ValueError("unexpected Git object response")
            offset += len(header) + 1
            size = int(header.split()[-1])
            check_text(blobs[oid], batch[offset:offset+size])
            offset += size + 1
            total += size
        if offset != len(batch):
            raise ValueError("incomplete Git object response")
    return total


def check(staged=False, tips=()):
    blobs = {}
    if staged:
        collect(git("ls-files", "--stage", "--full-name", "-z"), blobs)
    if tips:
        # Inspect every reachable tree, even if an asset was deleted before HEAD.
        # Peel tags to commits. Refuse pushes of standalone blobs and trees.
        commits = [git("rev-parse", "--verify", tip + "^{commit}").strip() for tip in tips]
        trees = git("rev-list", "--no-commit-header", "--format=%T", "--stdin",
                    data=b"\n".join(commits) + b"\n")
        for tree in set(trees.splitlines()):
            collect(git("ls-tree", "--full-tree", "-r", "-z", tree), blobs)
    size = check_blobs(blobs)
    print(f"Source check passed for {len(blobs)} unique Git blobs ({size:,} bytes).")


def working_copy():
    """Catch unstaged changes and new, visible files before they enter the index."""
    paths = git("ls-files", "--cached", "--others", "--exclude-standard", "-z")
    checked = 0
    for raw in paths.split(b"\0"):
        if not raw:
            continue
        name = raw.decode("utf-8")
        path = Path(name)
        if path.is_symlink() or (name not in EXACT and not SOURCE.fullmatch(name)):
            raise ValueError(f"{name!r} is outside the reviewed source paths")
        if not path.exists():  # unstaged deletion
            continue
        if not path.is_file() or path.stat().st_size > MAX_BYTES:
            raise ValueError(f"{name!r} is not a regular file within {MAX_BYTES} bytes")
        check_text(name, path.read_bytes())
        checked += 1
    print(f"Working copy includes {checked} reviewed source paths.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--staged", action="store_true", help="check only the index")
    mode.add_argument("--pre-push", action="store_true", help="read Git pre-push updates")
    mode.add_argument("--working", action="store_true", help="also check unstaged and new source files")
    options = parser.parse_args()
    try:
        if options.pre_push:
            tips = []
            for line in sys.stdin:
                _, oid, _, _ = line.split()
                if oid.strip("0"):  # a deletion sends no new objects
                    tips.append(oid)
            check(tips=tips)
        elif options.staged:
            check(staged=True)
        else:
            if options.working:
                working_copy()
            check(staged=True, tips=["HEAD"])
    except (ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(f"Source check blocked this operation. {exc}\n"
                 "Keep assets and generated builds local. Review the Git index and history.")


if __name__ == "__main__":
    main()

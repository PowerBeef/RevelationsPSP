"""Read-only equipment and input check. Each workflow has its own prerequisites."""
import argparse
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

import card
import replay
import review


def status(label, ready, detail):
    print(f"{'OK' if ready else '--'}  {label:<22} {detail}")


def command(*args):
    try:
        return subprocess.check_output(args, text=True, stderr=subprocess.DEVNULL).strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def compiler(compiler_name, sdk=None):
    flags = ["-std=c11", "-x", "c", "-fsyntax-only", "-"]
    sample = "#include <stdint.h>\n"
    if sdk:
        flags = ["-I" + str(Path(sdk) / "include")] + flags
        sample += "#include <pspkernel.h>\n"
    try:
        return subprocess.run([*shlex.split(compiler_name), *flags], text=True, input=sample,
                              capture_output=True).returncode == 0
    except (OSError, ValueError):
        return False


def diagnose(args):
    print("Local capabilities · optional items depend on the change")
    status("Python 3.10+", sys.version_info >= (3, 10), sys.version.split()[0])
    git = command("git", "rev-parse", "--short", "HEAD")
    status("Git checkout", bool(git), git or "use a Git checkout for source checks")
    hooks = command("git", "config", "--get", "core.hooksPath")
    enabled = (hooks and Path(hooks).resolve() == Path(".githooks").resolve()
               and all(os.access(Path(hooks) / hook, os.X_OK) for hook in ("pre-commit","pre-push")))
    status("Local Git hooks", enabled, hooks if enabled else "review README.md before enabling")
    status("Host C11", compiler(args.cc), args.cc)
    media = all(shutil.which(name) for name in ("ffmpeg","ffprobe"))
    status("FFmpeg and ffprobe", media, command("ffmpeg", "-version").split("\n")[0]
           if media else "needed for video and paired images")
    if args.image.is_file():
        matches = replay.digest(args.image) == card.SHA256
        status("Local US image", matches, "SHA-256 matches" if matches else "wrong SHA-256 for this revision")
    else:
        status("Local US image", False, "set IMAGE for local asset builds")
    sdk = command("psp-config","--pspsdk-path")
    driver = args.psp_cc or "psp-gcc"
    valid = (sdk and os.environ.get("PSPDEV") and (Path(sdk) / "lib/build.mak").is_file()
             and compiler(driver, sdk))
    status("PSP headers and C", valid, f"{driver} · {sdk}" if valid else
           "check PSPDEV, PATH and PSP_CC. Use the host compiler for CC")
    emulator = shutil.which(args.emulator)
    status("PPSSPP executable", bool(emulator), emulator or "set PPSSPP for a fresh replay")
    try:
        review.reference_id()
    except FileNotFoundError as exc:
        status("Reviewed 3DS take", False, f"missing {exc.filename}. Needed for make review")
    except (ValueError, OSError) as exc:
        status("Reviewed 3DS take", False, str(exc))
    else:
        status("Reviewed 3DS take", True, "CTM and video match, clock inputs and annotated stills present")
    print(f"Free space · {shutil.disk_usage('.').free / 1024**3:.1f} GiB. "
          "Reserve 1 GiB for a focused run and its review.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", required=True, type=Path)
    parser.add_argument("--cc", default="cc")
    parser.add_argument("--psp-cc", default="")
    parser.add_argument("--emulator", default=replay.EMU)
    diagnose(parser.parse_args())

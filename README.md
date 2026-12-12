# Resident Evil Revelations · Episode 1 on PSP

An unofficial PSP homebrew project covering seven rooms through the first encounter. This repository contains the engine, local conversion tools, tests, technical notes and measurements. **No game image, converted assets, recordings or playable build are included.**

[Engineering plan](docs/PORT_PLAN.md) · [Graphics overhaul](docs/GRAPHICS_OVERHAUL.md) · [PSP hardware and SDK research](docs/PSP_HARDWARE.md) · [Capture guide](docs/PARITY.md)

[Card inventory](docs/inventory.json) · [Movie statistics](docs/movies.json) · [Stage workload](docs/stages.csv)

## Source-only checkout

Use Git and Python 3.10+ from the repository root. Review [the hooks](.githooks) before enabling them in each clone. These commands work without a card image.

```sh
git config --local core.hooksPath .githooks
make source-check
make parity-test
```

Keep game files, extracted content, screenshots, saves, emulator profiles and the entire `build/` folder on your own machine. EBOOTs embed converted game assets. Never upload them through Git, LFS, releases, issues or build artifacts. References to files under `build/` in the guides refer to local outputs.

[The ignore rules](.gitignore) allow selected source paths. [The checker](tools/check_source.py) examines staged Git data before commit and the entire reachable history of each pushed tip before transfer. It rejects unapproved paths, symlinks, oversized files, binary content and common encoded payloads. Local hooks can be bypassed and cannot determine ownership. Review `git diff --cached` before each commit. Update both path lists intentionally when adding a new source location.

Building the game requires your own compatible local image and the [toolchain](#toolchain-and-viewer-tests). After `make episode`, open `build/Episode1/EBOOT.PBP` in PPSSPP or place it at `PSP/GAME/RevEpisode1/EBOOT.PBP` on your homebrew-capable PSP.

## Play the opening route

**To jump to the encounter**, press Start, then D-pad Up while paused. Follow the path on the Select map around the counter, walk up to the drain and press Cross. Hold Triangle to track the Ooze and press Square to fire. Focused fire at a distance uses a first-person view. Moving back during the windup can evade a grab. For a close attack, press Cross and stay in range until contact. Repeated presses can chain attacks. Parker flanks the enemy and checks for a clear shot before each assist. Jill must land the finishing hit.

**When the Cross prompt appears, tap and release Cross about six or seven times a second.** Holding counts once. The teal bar fills with each press. When it says BREAKING, the escape will play at the next opening. If the first opening passes, keep tapping through the longer struggle. The thin red bar shows the remaining time. After a loss, release Cross and press again to retry.

For the full route, head for the lifebuoy, turn right and climb the stairs. At the chained hatch, face the padlock, press Square to break it and press Cross to enter. Follow the gold markers through the hold, passage, storeroom, lower passage and dining room. Check the drain in the galley. White markers indicate return hatches. The galley locks during the encounter.

| PSP input | Action |
| --- | --- |
| Nub or D-pad up/down | Walk forward or back |
| Nub or D-pad left/right | Turn |
| Hold L while steering | Strafe |
| Hold R | Run |
| Circle | Turn around |
| Cross | Enter a hatch, inspect the drain, attack up close, tap to escape or retry after defeat |
| Hold Triangle | Track the Ooze and strafe while focused |
| Square | Break the deck lock or fire during the encounter. Reload is automatic while reserves last |
| D-pad Up while paused | Jump directly to the galley |
| Select | Open or close the route map |
| Start | Pause, see controls, or resume |
| Square while paused | Load the most recent valid checkpoint |
| Triangle while paused | Restart the route from the deck |

Room changes, the start of combat and victory save to alternating records under `ms0:/PSP/SAVEDATA/REVE02`. Boot loads the latest valid record. The galley shortcut and restarting leave the last checkpoint intact until the next save. Ammo carries through hatches. After a loss, Cross restarts the fight with the original inventory from the combat checkpoint. Version 1 records still load with the old default inventory and an open deck hatch. REVE01 saves remain separate.

This **seven-room prototype** uses the supplied stage, collision, actors, motion tracks, handheld props, door sound and eleven combat cues. Jill and the Ooze follow paired motions through the catch, struggle, escape or defeat. The route, reveal, AI, damage, controls, camera, lighting and HUD are PSP adaptations. Some props, effects, dialogue, music, cinematics and later events are missing. Physical hardware performance remains untested.

## Episode build and tests

After setting up PSPDEV as described below, run these from the project root.

```sh
make episode-test   # Cook assets, test route, collision, audio and checkpoint recovery
make episode        # Build the interactive version
make episode-smoke  # Build the auto-playing regression version
make encounter-smoke  # Build the separate failed-grab and winning replay
```

The [converter](tools/episode.py) produces a single local pack. [Simulation](runtime/episode/game.h), [drawing](runtime/episode/display.h), [mixing](runtime/episode/audio.h) and [save code](runtime/episode/save.h) are shared with the replay. The host test also traverses the return path and simulates a truncated save. The replay uses simulated commands and separate saves under `REVE02TEST`. Run it only with a disposable stick. In software renderer mode it writes 512-stride RGB565 frame captures to the stick root and a result summary in `route.txt`. Expect room 6, completion, successful reload and audio flags of 1, and a positive sample count. Room indices start at zero.

## Graphics study

Run `make graphics-audit` with the host compiler and your local image. Open `build/graphics-audit/index.html` to compare the chained hatch, switch between matched and full PSP frames, test visibility estimates and calculate texture residency at a doorway. Prepared parity data enables the image pairs. FFmpeg adds native-width captures and prop textures. The audit in `build/graphics-audit/audit.json` counts submissions and memory on the host. Physical timing remains open.

Start the next graphics change with [the hatch plan](docs/GRAPHICS_OVERHAUL.md). The [hardware guide](docs/PSP_HARDWARE.md) links the PSP architecture, PSPSDK implementations, sample programs and original lighting research behind the plan.

## Azahar comparison

The local comparison report in `build/parity/index.html` includes 31 paired views, local encounter durations and a player showing emulation speed and game FPS separately. The focused video starts with the six rounds visible on the 3DS retry. The full PSP route carries nine rounds into the fight because it spends one at the hatch. Both use the same combat code.

Use `make reference-report` after the full replay to analyze the saved take. After running the focused replay on its own test stick, use `make encounter-videos` to validate the recordings, encode the clips and refresh the report. For a quick refresh using prepared frames, use `make parity`. See the [capture guide](docs/PARITY.md) for exact commands and local paths to clips, timing intervals, button counts and machine-readable results.

## Original static viewer

The earlier study remains available separately. Its orbit controls apply only to this viewer.

### Run the viewer

Open `build/EBOOT.PBP` in PPSSPP, or copy that file to `PSP/GAME/RevDeck/EBOOT.PBP` on a PSP set up to run homebrew. It embeds only the converted scene it needs. Keep the image, converted data, screenshots and EBOOT private. The build directory is ignored by Git.

| PSP control | Viewer action |
| --- | --- |
| Analog nub or D-pad left/right | Orbit. Nub up/down changes elevation |
| Hold L + nub | Pan across deck |
| D-pad up/down | Dolly closer/farther |
| Hold R | Magnify and slow orbit |
| Select | Switch between perspective and overhead |
| Triangle / Circle | Hide labels / reset |
| Start / Home | Pause and show help / system exit |

## Toolchain and viewer tests

Use Python 3.10+, a host C compiler and Make. Building EBOOT also needs [PSPDEV](https://github.com/pspdev/pspdev#up-and-running) with its host libraries, `PSPDEV` set to its root and `$PSPDEV/bin` on PATH. This study used the [v20261203 arm64 release](https://github.com/pspdev/pspdev/releases/tag/v20261203) with GCC 15.2.0. On this Mac the trial SDK and missing libmpc dependency were staged in a temporary folder. They were not installed globally. The compiled viewer runs independently of those tools.

From the project root, keep the supplied image named `ResidentEvil-Revelations(USA).3ds` or set Make's IMAGE variable to the path of that exact file. The reader opens it read-only and requires SHA-256 `8c5770c06d3745f5edec3b01ecd8395ad7d14866a6242b0ce4422334c879ffdf`. The card reader only handles this readable revision. The full movie check uses a temporary file for one movie at a time and was tested with FFmpeg 9.1.

```sh
make audit      # Re-read all ARC members and compare with the recorded inventory
make test       # Generate the deck, check binary structure and test the input logic
make            # Generate build/EBOOT.PBP
make smoke      # Generate a separate, auto-exiting test EBOOT
make movies     # Decode all movie frames on the host and compare track durations
```

The last command needs FFmpeg and ffprobe. For a quick four-frame check per file, run `python3 tools/movies.py "ResidentEvil-Revelations(USA).3ds"`. Audio durations come from headers only. Run the smoke EBOOT only with a disposable memory stick directory. It overwrites deck.raw, plan.raw and help.raw there. Choose PSP-1000 and software rendering in PPSSPP for CPU-visible framebuffer captures. Hardware rendering can leave those CPU reads blank. The following example uses the local macOS app and a project-only stick.

```sh
mkdir -p build/memstick
/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL --windowed --pause-menu-exit \
  --memstick "$PWD/build/memstick" "$PWD/build/smoke/EBOOT.PBP"
for f in deck plan help; do
  ffmpeg -y -f rawvideo -pix_fmt bgr565le -s 512x272 -i "build/memstick/$f.raw" \
    -vf crop=480:272:0:0 -frames:v 1 "build/$f.png"
done
```

The smoke variant renders the same scene code and switches views programmatically at frames 15, 30 and 45. Inspect the deck for coherent geometry and material placement, the overhead for unbroken railings, and help for readable labels. Exercise the controls separately. A fresh checkout requires the local card image and a rebuild to generate the picture and EBOOT.

## Viewer code map

- [card.py](tools/card.py) reads the first NCCH's RomFS and ARC v16 records. [audit.py](tools/audit.py) measures files and members separately.
- [cook.py](tools/cook.py) resolves the Kanpan MOD/MRL material references and converts three mip levels per base texture.
- [main.c](runtime/main.c) submits the native GU display list. [controls.h](runtime/controls.h) handles analog input and modal transitions. [hud.h](runtime/hud.h) batches overlay rectangles.
- [tests](tests) cover the bounded reader, ETC1 decoding, swizzle, final mesh bounds and control behavior. See [the plan](docs/PORT_PLAN.md) for untested assumptions and production work.

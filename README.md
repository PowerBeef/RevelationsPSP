# RevelationsPSP

A native PSP homebrew prototype of the opening of *Resident Evil Revelations*. The playable route connects **seven rooms** from the boarding deck to the first galley encounter. It targets the PSP-1000 at 480 × 272 with a 30 Hz simulation.

**Source only.** This repository contains the engine, conversion tools, tests and engineering notes. Building the playable section requires your own compatible US Rev. 00 card image. Game data, recordings, saves, EBOOTs and ISOs stay local.

[Resume from a fresh clone](docs/DEVELOPMENT.md#resume-from-a-fresh-clone) · [Build the episode](#episode-build-and-tests) · [Playtest demo](#private-playtest-demo) · [Play and controls](#play-the-opening-route) · [Roadmap and resume checklist](docs/PORT_PLAN.md#ep16-checkpoint) · [EP16 implementation](docs/IMPLEMENTATION.md) · [Development workflow](docs/DEVELOPMENT.md) · [Reference capture](docs/PARITY.md)

## Current status

**EP16 Playtest 02** is the latest reviewed checkpoint. EP16 is the pack format. The private EBOOT and movie ISO share the demo save slots. The [cold-start test](docs/IMPLEMENTATION.md#suit-color-after-a-cold-start) verified matching suit colors after starting on deck or loading the dining room. Next up are a fresh timed profile, a cost comparison for the suit highlights and a five-route soak.

The prototype covers the opening section of Episode 1 through victory in the galley. It includes the following features.

- **Exploration** with two-way hatches, collision, stairs, a route map and alternating checkpoints.
- **The chained deck hatch** with a focus view, breakable lock, animated chain and hinged door.
- **The galley drain** with its cover, overhead inspection, two spoken lines, subtitles and a fade into the encounter.
- **Three optional movies** with stereo audio and English subtitles for the opening, the galley and the aftermath.
- **The first encounter** with enemy and partner AI, ranged and close attacks, early and late grab escapes, defeat and retry.
- **PSP rendering** with streamed rooms, cached textures, animated fans, lighting, fog, contact shadows and skinned characters.

Some props, effects, dialogue and music, other cinematics, additional languages and later sections remain unfinished. The camera, AI, interaction rules and lighting include PSP-specific adaptations. **Physical PSP performance is unverified.**

The host graphics audit counts 36 draw calls at the first lock prompt, down from 134 in EP04. The scripted route peaks at 19,604 world triangles per frame. The renderer now uses room-local coordinates to stabilize overlapping surfaces when Jill aims in the kitchen. The [galley test](docs/IMPLEMENTATION.md#galley-aim) checks 51 consecutive aiming frames. See [measurements and limits](docs/IMPLEMENTATION.md#measurements) for the test conditions and interpretation.

## Source-only checkout

To return after removing a working folder, follow the [restore checklist](docs/DEVELOPMENT.md#resume-from-a-fresh-clone) before rebuilding. Git contains the complete source checkpoint. A previous take, exact playtest builds and in-game progress require a separate private copy. A new checkout can still run the portable tests without these files.

Use Git, Make, Python 3.10+ and a host C11 compiler. The following checks work without a card image, PSP SDK or emulator. Review the [Git hooks](.githooks) before enabling them in each clone.

```sh
git config --local core.hooksPath .githooks
make help
make doctor
make check
```

`make doctor` reports which tools and local inputs are available. `make check` runs the source safeguards, portable Python tests and C tests for controls, timing, visibility and movie packet handling. Install FFmpeg and ffprobe to exercise the optional media fixture.

### Keep game data local

Keep the card image outside the checkout when practical. The entire `build/` directory is private, including generated packs, captures, reports, emulation profiles and saves. **The playable EBOOT embeds converted game assets.** Keep it and all `.RVM` movie files out of Git, LFS, issues, releases and CI artifacts.

The [ignore rules](.gitignore) and [source checker](tools/check_source.py) allow selected paths and reject binary, oversized and encoded payloads. The hooks check staged content before commit and every reachable tree of each proposed push. They cannot establish asset ownership. Review `git diff --cached` and run `make source-check` before publishing.

## Episode build and tests

Install [PSPDEV](https://github.com/pspdev/pspdev#up-and-running) with its host libraries. Keep `CC` set to the host compiler. Replace both paths below with your own paths and run the commands from the repository root.

```sh
export PSPDEV="/path/to/pspdev"
export PATH="$PSPDEV/bin:$PATH"
export IMAGE="/path/to/ResidentEvil-Revelations(USA).3ds"
psp-config --pspsdk-path
make doctor
make episode
```

The [reader](tools/card.py) opens the image read-only and checks its SHA-256 against the [US Rev. 00 inventory](docs/inventory.json). The default filename is `ResidentEvil-Revelations(USA).3ds` in the project root. The supported image has SHA-256 `8c5770c06d3745f5edec3b01ecd8395ad7d14866a6242b0ce4422334c879ffdf`.

**Open `build/Episode1/EBOOT.PBP` in PPSSPP.** For a homebrew-capable PSP, copy the entire file to `PSP/GAME/RevEpisode1/EBOOT.PBP` on a test stick. The [converter](tools/episode.py) packages resident data and a streamed room archive in this single file. Keep the file intact. Close the previous game session and boot the new EBOOT directly. In-game checkpoints carry forward. A PPSSPP save state can restore the old executable and graphics data. Plain `make` builds the [older deck viewer](#original-static-viewer).

### Optional story playback

Run `make story` with FFmpeg installed to build the game and convert the three movies. Keep `INTRO.RVM`, `GALLEY.RVM` and `ENDING.RVM` beside `EBOOT.PBP` in the same folder. Together they add about 79 MiB. The game looks for each file separately. Missing movies are skipped, and a damaged stream returns to play with a warning. `make episode` leaves existing movie files in place.

The opening plays on a fresh boot with no valid checkpoint. Inspecting the drain plays the galley scene once before the combat checkpoint. Victory saves before the closing scene. During a movie press **Start** to pause or resume and **Cross** to skip. A retry or restored combat checkpoint resumes the fight directly.

### Private playtest demo

`make demo` builds `build/episode-demo/EBOOT.PBP`. This is the interactive seven-room route with the title **Revelations - Episode 1 Demo**. It includes the room archive and runs without any other files. All demo formats read and write `PSP/SAVEDATA/REVE02DEMO`, separate from the regular game and automated runs.

For a **single file with all three movies**, build the game ISO with a local card image, PSPDEV, FFmpeg and `bsdtar` from libarchive. Use a fresh run name for each build.

```sh
make demo-iso RUN=playtest-01
make demo-iso-verify RUN=playtest-01
```

Open `build/isos/playtest-01/Revelations-EP16-Demo.iso` directly in PPSSPP. Keep the ISO intact. The opening, galley and ending scenes play from the image. The matching `SHA256SUMS` file lets you check a transfer. The EBOOT and ISO share in-game checkpoints, so use a fresh test profile to watch the opening if another demo already saved. Back up `REVE02DEMO` before switching devices. Keep all builds local and private.

When upgrading either demo, exit the previous session and start the new file directly. An old emulator save state can restore the earlier renderer, including the [blue and white patches on Jill's suit](docs/IMPLEMENTATION.md#suit-color-after-a-cold-start). Keep using the in-game checkpoint.

For an **EBOOT installation**, prepare both ZIPs with the same card image, PSPDEV and FFmpeg.

```sh
make demo-kit RUN=playtest-01
make demo-verify RUN=playtest-01
```

Under `build/demos/playtest-01/`, `Revelations-EP16-Demo.zip` includes the three route movies and `Revelations-EP16-Core.zip` contains only the EBOOT. The folder also contains the unpacked installation, `PLAYTEST.txt` and `SHA256SUMS`. Verification reopens both ZIPs, checks their file lists and hashes, and works offline without rebuilding.

Extract **one** package per device. In PPSSPP, open `PSP/GAME/REVDEMO/EBOOT.PBP` directly. On a homebrew-capable PSP, copy the `REVDEMO` folder into `PSP/GAME/` on the test stick. Preserve any existing game folder and checkpoints first. Use a fresh folder for Core so an older installation cannot supply the movies. For a quick galley test, press **Start**, then **D-pad Up**. Keep the ZIPs and extracted files private.

### Local tests

| Command | Purpose |
| --- | --- |
| `make episode-test` | Test the local route, collision, encounter, save recovery and audio on the host |
| `make host-check` | Run the full host suite, graphics audit and source checks |
| `make psp-builds` | Compile the playable game, full-route replay and focused encounter replay |
| `make gallery-builds` | Compile diagnostic rendering variants without starting PPSSPP |

## Play the opening route

1. Head toward the lifebuoy, turn right and climb the stairs. Face the chained hatch. Hold **Triangle** for a close view if desired. Press **Square** once to break the lock, then **Cross** to enter.
2. Use **Select** to follow the gold route markers through the cargo hold, passage, storeroom, lower passage and dining room. White markers indicate return hatches.
3. In the galley, go around the counter and press **Cross** at the drain. To jump straight to this room, pause with **Start**, then press **D-pad Up**.
4. Hold **Triangle** to track the enemy and press **Square** to fire. Move back during a windup to evade a grab. Press **Cross** up close and stay in range through contact. Parker looks for a clear angle to assist. Jill must land the finishing hit.

**Grab escape** works by tapping and releasing **Cross** about six or seven times per second. Holding it counts once. The teal bar fills with each press. When the prompt reads **Escape**, the escape plays at the next opening. Keep tapping if the first opening passes. The thin red bar shows the remaining time. After defeat, release Cross and press it again to retry.

| PSP input | Action |
| --- | --- |
| Nub or D-pad up/down | Walk forward or back |
| Nub or D-pad left/right | Turn |
| Hold L while steering | Strafe |
| Hold R | Run |
| Circle | Turn around |
| Cross | Enter a hatch, inspect the drain, attack up close, tap to escape or retry after defeat |
| Hold Triangle | Focus on the nearby deck lock or track the Ooze and strafe during combat |
| Square | Break the deck lock or fire during the encounter. Reload is automatic while reserves last |
| D-pad Up while paused | Jump directly to the galley |
| Select | Open or close the route map |
| Start | Pause, see controls, or resume |
| Square while paused | Load the most recent valid checkpoint |
| Triangle while paused | Restart the route from the deck |

Room changes, the start of combat and victory save to alternating records under `ms0:/PSP/SAVEDATA/REVE02`. Boot loads the latest valid record. The galley shortcut and restarting leave the last checkpoint intact until the next save. Ammo carries through hatches. After a loss, Cross restarts the fight with the original inventory from the combat checkpoint. Version 1 records still load with the old default inventory and an open deck hatch. REVE01 saves remain separate.

## Compare a change

The [development workflow](docs/DEVELOPMENT.md) explains how to preserve a control and compare the same event between builds. Set `PPSSPP` to the PPSSPPSDL executable if needed. Use a fresh name for each capture and use the same name for the corresponding check and review.

```sh
make replay-fight RUN=first-control
make replay-check RUN=first-control
make review RUN=first-control
```

The replay uses isolated profiles and `REVE02TEST` saves. The full review also needs FFmpeg, ffprobe and the [reviewed local Azahar recording](docs/PARITY.md). Open `build/reviews/<id>/review.md` for the 35 event pairs, seven timing intervals and focused clips. A finished `review.json` records automated completion. Inspect camera framing, animation and contact in motion separately.

### Rendering and performance checks

`make graphics-audit` produces `build/graphics-audit/index.html` using only the host tools and compatible image. The following checks use PPSSPP except for the offline story reference comparison. Run them separately so framebuffer capture work stays out of the timing runs.

```sh
make gallery-check RUN=rooms          # Compare 229 native views with and without cell rejection
make gallery-coverage-check RUN=ids   # Check visible surface IDs separately from shading
make gallery-accelerated-check RUN=gpu  # Accelerated color pair plus the cold-start suit check
make gallery-suit-check RUN=suit     # Run just the accelerated suit check
make story-quick RUN=playback         # Check movie transitions, recovery and cold reload
make story-check RUN=full-movies      # Play all three route movies and three stress cases
make story-reference RUN=sync         # Check picture timing against the local Azahar take
make profile-run RUN=route            # Log a timed route without capturing images
make material-study RUN=materials     # Compare suit reflections off and on
make soak-run RUN=endurance           # Repeat the scripted route five times
```

For hardware tests, follow the [physical PSP protocol](docs/IMPLEMENTATION.md#physical-psp-protocol). It covers the private device kit, trace import and manual checks.

## Engineering notes

- [EP16 implementation and measurements](docs/IMPLEMENTATION.md) and [development workflow](docs/DEVELOPMENT.md)
- [3DS reference and parity guide](docs/PARITY.md), [original EP04 graphics study](docs/GRAPHICS_OVERHAUL.md) and [PSP hardware research](docs/PSP_HARDWARE.md)
- [Production plan](docs/PORT_PLAN.md), [card inventory](docs/inventory.json), [movie statistics](docs/movies.json) and [stage workload](docs/stages.csv)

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

The viewer uses the same toolchain and local image as the episode. The local macOS build used the [v20261203 arm64 SDK](https://github.com/pspdev/pspdev/releases/tag/v20261203) with GCC 15.2.0. For SDKs that require a compiler wrapper, pass `PSP_CC=your-wrapper` to `make doctor` and the PSP targets. The movie checks use a temporary file for one movie at a time.

For the original viewer and the inventory checks, use the following targets.

```sh
make audit      # Re-read all ARC members and compare with the recorded inventory
make test       # Generate the deck, check binary structure and test the input logic
make            # Generate build/EBOOT.PBP
make smoke      # Generate a separate, auto-exiting test EBOOT
make movies     # Decode all movie frames on the host and compare track durations
```

The last command needs FFmpeg and ffprobe. For a quick four-frame check per file, run `python3 tools/movies.py "ResidentEvil-Revelations(USA).3ds"`. Audio durations come from headers only. Run the smoke EBOOT only with a disposable memory stick directory. It overwrites deck.raw, plan.raw and help.raw there. Choose PSP-1000 and software rendering in PPSSPP for CPU-visible framebuffer captures. Hardware rendering can leave those CPU reads blank. The following example assumes a dedicated `build/viewer-stick` profile already configured for PSP-1000 software rendering. Keep viewer output separate from the Episode 1 sticks.

```sh
mkdir -p build/viewer-stick
/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL --windowed --pause-menu-exit \
  --memstick "$PWD/build/viewer-stick" "$PWD/build/smoke/EBOOT.PBP"
for f in deck plan help; do
  ffmpeg -y -f rawvideo -pix_fmt bgr565le -s 512x272 -i "build/viewer-stick/$f.raw" \
    -vf crop=480:272:0:0 -frames:v 1 "build/$f.png"
done
```

The smoke variant renders the same scene code and switches views programmatically at frames 15, 30 and 45. Inspect the deck for coherent geometry and material placement, the overhead for unbroken railings, and help for readable labels. Exercise the controls separately. A fresh checkout requires the local card image and a rebuild to generate the picture and EBOOT.

## Viewer code map

- [card.py](tools/card.py) reads the first NCCH's RomFS and ARC v16 records. [audit.py](tools/audit.py) measures files and members separately.
- [cook.py](tools/cook.py) resolves the Kanpan MOD/MRL material references and converts three mip levels per base texture.
- [main.c](runtime/main.c) submits the native GU display list. [controls.h](runtime/controls.h) handles analog input and modal transitions. [hud.h](runtime/hud.h) batches overlay rectangles.
- [tests](tests) cover the bounded reader, ETC1 decoding, swizzle, final mesh bounds and control behavior. See [the plan](docs/PORT_PLAN.md) for untested assumptions and production work.

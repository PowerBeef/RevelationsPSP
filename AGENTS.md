# RevelationsPSP

Work from the project root. The Episode 1 runtime in `runtime/episode/` covers seven rooms from the boarding deck through the first galley encounter. Use [README.md](README.md) for current controls and builds, [docs/PARITY.md](docs/PARITY.md) for capture and comparison, and [docs/PORT_PLAN.md](docs/PORT_PLAN.md) for longer-term design. Check the code and fresh test output when older milestone counts or proposed bindings differ.

## Development loop

Keep this repository source-only. Never stage or upload the card, extracted or converted assets, images, audio, footage, saves, executable builds or generated reports containing media. Use the project hooks in `.githooks` and run `make source-check` before pushing. Review staged changes and outgoing commits even when automated checks pass. See the [checkout instructions](README.md#source-only-checkout).

1. Start with the requested behavior or visual difference. Identify the room, starting state, input, expected result and corresponding reference event. Reuse existing footage before recording another run.
2. Reproduce the issue in the smallest relevant test or replay. Add a regression case for the failure when practical. Change the shared runtime or converter so the fix reaches both interactive play and replay.
3. Run the relevant host checks first. For changes to gameplay or converted content, rebuild both Episode 1 EBOOTs, run the PSP replay and inspect the affected frames and event sequence. Exercise manual controls separately when bindings or prompts change.
4. Report what changed, what actually ran, links to the useful local artifacts and any remaining discrepancies. Distinguish observed 3DS behavior, PSP design choices and unverified assumptions. Update the corresponding guide when the workflow or controls change.

## Where to make changes

| Area | Files and checks |
| --- | --- |
| Assets and animation | `tools/card.py` reads the supplied image. `tools/cook.py`, `tools/episode.py` and `tools/motion.py` convert materials, rooms, collision and poses. Keep binary layouts, clip ranges and the C readers in sync. Inspect suit textures, hair alpha and contact poses in motion. |
| Movement and encounters | `runtime/episode/game.h` owns movement and transitions. `combat.h`, `grapple.h` and `partner.h` handle attacks, paired actions and support. Keep gameplay on 30 Hz simulation ticks. Distinguish a held button from a fresh press. Test interruption, defeat, retry and victory in `tests/encounter.h`. |
| Collision and navigation | `route.h` supplies chart and replay waypoints. Check both directions, corners and off-route obstructions with `tests/episode.c` and `tests/geometry.h`. Fix wall crossings at their source. Moving a waypoint can hide a broken wall. |
| Platform and presentation | `runtime/episode/main.c` maps controls and drives replay. `display.h` draws the scene and HUD using `camera.h` and `animation.h`. `audio.h` mixes sound. The converter and runtime share `motions.inc` and `sounds.inc`. Target PSP-1000, 32 MiB RAM, 2 MiB eDRAM, 480×272 and one stick. Track memory impact when growing the embedded pack. |
| Checkpoints | `runtime/episode/save.h` alternates two checksummed generations. Preserve old-save loading and test truncated writes, carried inventory and the combat restart state. Keep interactive `REVE02` saves separate from `REVE02TEST`. |

## Build and verify

Use Python 3.10+, Make and a host C compiler. Asset builds use the read-only US image named in the Makefile. Quote paths containing spaces or parentheses. Let Make reuse unchanged packs. Check that generated assets rebuild when converter inputs change.

For PSP builds, set `PSPDEV`, add `$PSPDEV/bin` to `PATH` and check `psp-config --pspsdk-path`. This Mac has used a temporary SDK under `/private/tmp/revpsp.*/pspdev`. Verify the installation before reuse. If it needs its `local-psp-gcc` wrapper, pass `CC=local-psp-gcc` only to the PSP build command. Keep host tests on the host compiler.

| Task | Root command |
| --- | --- |
| Episode simulation, geometry, save recovery and audio | `make episode-test` |
| Python suite and viewer controls | `make test` |
| Image and event comparison | `make parity-test` |
| EP04 graphics, material and memory audit | `make graphics-audit` with the host compiler. See [the overhaul plan](docs/GRAPHICS_OVERHAUL.md) and [hardware sources](docs/PSP_HARDWARE.md). |
| Timing analysis without the game image | `PYTHONPATH=tools python3 -m unittest discover -s tests -p test_timing.py` |
| Interactive and automated PSP builds | `make episode episode-smoke` |
| Focused failed grab and winning fight | `make encounter-smoke`, run on `build/encounter/stick`, then `make encounter-videos` per [the guide](docs/PARITY.md) |
| Inventory or movie pipeline changes | `make audit` or `make movies` as relevant |

Deliver `build/Episode1/EBOOT.PBP` for play. Plain `make` builds the older static viewer. For a quick manual encounter check, press Start, then D-pad Up, follow the map to the drain and press Cross. Run the full route for progression changes.

### PPSSPP replay

The smoke target only builds the replay. On macOS, use the project test memory stick with PSP-1000 and software rendering enabled. Preserve any prior captures needed for comparison before running it.

```sh
/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL --windowed --pause-menu-exit \
  --memstick "$PWD/build/memstick" "$PWD/build/episode-smoke/EBOOT.PBP"
```

Wait for exit. Verify that `build/memstick/route.txt`, `events.csv` and affected `.raw` files are fresh. The current route should end with `room 6`, `done 1`, `saved 1`, `audio 1` and positive `samples`. Check for blank frames and inspect the actual images. An emulator pass leaves physical PSP timing and memory use unverified.

## Reference and timing

- Use standalone Azahar on Apple Silicon as the 3DS reference. Keep the card image, extracted assets, captures, saves and EBOOTs local. Avoid blanket cleanup of `build/`. It contains the original recording in `build/take/` and isolated emulator profiles. Record new takes in separate folders with their own saves.
- Follow the [capture guide](docs/PARITY.md) for the pinned profile, app bundle launch and window-only video with audio. Save the CTM and visible speed and App FPS counters alongside footage. Finalize the recorder, stop emulation, confirm the movie saved, then quit Azahar.
- Use `build/take/timing.csv` to exclude slow, stale or missing intervals. Inspect intervals marked `review` for pauses, retries and loading before measuring. Count button press edges in the CTM. Video frames, controller polls, App FPS and PSP ticks are different clocks. Use `video_seconds` for seeking and `seconds` only for aligned gameplay time.
- With FFmpeg and ffprobe available, use `make parity` for quick comparisons against prepared frames. Use `make reference-report` to rebuild the report from the saved recording, [docs/take.csv](docs/take.csv) and the latest replay. The CTM hash, screenshot indices and input windows in `tools/reference.py` and the annotations are specific to that recording.
- When adding an event, keep the replay name in `runtime/episode/main.c`, the expected views in `tools/parity.py` and the reference annotation consistent. Only annotate events visible in the recording.
- The focused and full captures share `runtime/episode/replay.h`. The reference report compares regenerated `grab_inputs.inc` and `action_inputs.inc` with the reviewed fixtures. Investigate drift before updating them. `--require-encounter` checks local HUD durations. `--require-clips` verifies that the focused videos match the reference and full-route event times.
- Review `build/parity/index.html` and `build/parity/report.json`. Pair events by their meaning and compare pose, camera, event order and inventory. Leave unknown values empty. `--require-views` checks image coverage. `--require-complete` also needs aligned times. A full set of image pairs alone cannot establish fidelity.
- For before-and-after views, preserve the earlier report and matching raw frames in a separate [baseline folder](docs/PARITY.md#compare-psp-builds). Use `make parity BASELINE="path to snapshot"`. Check that both runs use the same reference frame and a comparable action.

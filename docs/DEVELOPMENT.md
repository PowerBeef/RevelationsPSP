# Port development workflow

Use one observed behavior or visible defect as the unit of work. Keep a control build, change one cause, repeat the same inputs and compare the same event. A good result preserves play, improves the target scene and fits the weakest supported machine.

[Setup and controls](../README.md) · [EP16 runtime and tests](IMPLEMENTATION.md) · [Reference capture](PARITY.md) · [Graphics work packages](GRAPHICS_OVERHAUL.md) · [Hardware evidence](PSP_HARDWARE.md) · [Production plan](PORT_PLAN.md)

## Resume from a fresh clone

Start in a new directory. For a source-only return, use Git, Python 3.10+, Make and a C11 host compiler. Review the two scripts under `.githooks/` before enabling them. A clone does not inherit the hooks setting.

```sh
git clone https://github.com/PowerBeef/RevelationsPSP.git
cd RevelationsPSP
git status --short --branch
git config --local core.hooksPath .githooks
make check
make doctor
```

### With the private Playtest 02 backup

Start with the backup's `RESTORE.md` for the exact source revision and offline Git bundle. Verify its checksums before extraction. Keep the backup outside the checkout. Restore only into a fresh checkout of that revision, before rebuilding or starting an emulator. Allow about 11 GiB for the extracted files plus working space for new captures. Preserve relative symbolic links under `build/take/native/`.

The compact archive contains the US card, the reviewed Azahar take, the current EBOOTs, demo ZIPs and movie ISO, project save records, selected reviews, movie sessions and galley evidence. It omits most historical experiments, the SDK, emulator applications and saves on other devices. Some older run directories contain only savedata. A complete named run requires `capture.json`, and a completed review requires `review.json`.

From the restored repository root, confirm the private files before rebuilding. These checks use the saved evidence and require no emulator launch. The ISO check uses `bsdtar`.

```sh
make doctor
make demo-verify demo-iso-verify RUN=EP16-Playtest-02
make replay-check RUN=ep16-playtest02-suit-resume
make story-verify RUN=ep16-playtest02-full-vulkan
make story-verify RUN=ep16-playtest02-suit-story
```

Open `build/reviews/ep16-playtest02-suit-resume-20261213T033800694986Z/review.md`. Expect 35 paired events and seven HUD intervals, with a maximum absolute timing difference of 65 ms. The recorded commit and dirty flag describe the original capture. Preserve them. Restoring the source does not change the capture's provenance. Use the [roadmap](PORT_PLAN.md#resume-ep16) for the next test.

### With source only

Use the [episode setup](../README.md#episode-build-and-tests) to configure your own verified US Rev. 00 image and a persistent PSPDEV installation. The temporary SDK used during development no longer exists. Confirm `psp-config --pspsdk-path` and the compiler check in `make doctor`. Use `make host-check` with the card and `make psp-builds` with the SDK. Build optional movies with `make story`. Choose fresh names for new demo exports and captures.

A full parity review also needs the [original Azahar take](PARITY.md). Rebuilding the game cannot restore the recording, previous saves or the original baseline. Without that evidence, work on source or host checks, or record a separate control and describe its provenance. Keep the first new review independent if there is no earlier completed baseline.

## 1. Choose the shortest useful check

Run commands from the root. `make help` lists the entry points. `make doctor` reads the local configuration, checks required executables, verifies the card hash when present and identifies the reviewed CTM and video. It installs nothing and opens no emulator. A dash means the capability needs attention only if the selected task uses it.

| Situation | Command | Evidence and limits |
| --- | --- | --- |
| Source checkout, documentation or synthetic test change | `make check` | Git source checks, portable Python tests, synthetic graphics and replay fixtures, C tests for controls, timing and visibility. Requires Git, Python 3.10+, Make and a C11 host compiler. A media test can skip if FFmpeg or ffprobe is missing. |
| One gameplay change during iteration | `make episode-test` | Runs the host game, geometry, combat, save recovery and audio tests against the locally cooked Episode 1 pack. |
| Converter or runtime change ready for regression | `make host-check` | Runs `episode-test`, `test` including the deck pack check, `graphics-audit` and source checks. Requires the US image. Host counts do not establish hardware time. |
| PSP builds only | `make psp-builds` | Builds the interactive game, full-route replay and focused replay. Output paths are under `build/Episode1`, `build/episode-smoke` and `build/encounter-smoke`. Only the first EBOOT is for play. |
| Private playtest on several devices | `make demo` or `make demo-kit RUN=playtest-01`, then `make demo-verify RUN=playtest-01` for a kit | The [interactive demo](../README.md#private-playtest-demo) uses `REVE02DEMO`. Check the extracted EBOOT and both package layouts on isolated sticks. Record model, renderer, build checksum and checkpoint behavior. |
| Single-file demo with movies | `make demo-iso RUN=disc-01`, then `make demo-iso-verify RUN=disc-01` | Requires libarchive `bsdtar`. Boot the ISO alone on a fresh stick, pause and skip the opening, inspect the drain and finish the encounter. Cold-load a demo checkpoint in each format. Preserve the regular and automated saves. |
| Scene, movement, rendering or progression | `make replay RUN=hatch-control` | Builds the game and route replay. Runs PPSSPP with a fresh software-rendering profile and records the completed capture. |
| Player, enemy, partner, encounter, audio or clock | `make replay-fight RUN=fight-control` | Includes the full route. A second stick records held-input failure, a normal retry and a complete winning attempt. Reserve about 1 GiB for a focused run and its review. |
| Recheck a saved run | `make replay-check RUN=fight-control` | Rechecks the stored files and trace without launching PPSSPP, reading the original card or rebuilding. |
| Compare with the reviewed Azahar take | `make review RUN=fight-control` | Builds a fresh local evidence folder, compares frames and durations, checks host/PSP agreement and generates videos for a focused run. Keep the captured EBOOTs in place. Requires the card, reviewed take, host compiler, FFmpeg and ffprobe. |
| Visibility, props, lighting or shading | `make gallery-check RUN=color-a` and `make gallery-coverage-check RUN=ids-a` | Compare 229 native views with and without visibility rejection, then repeat with surface IDs. Run `make gallery-accelerated-check RUN=gpu-a` and `make gallery-coverage-check RUN=gpu-ids ACCELERATED=1` with fresh names. Keep the source counts in `geometry.txt`. `make gallery-builds` compiles only. |
| Suit color after loading a save | `make gallery-suit-check RUN=suit-a` | Compare [three matched galley poses](IMPLEMENTATION.md#suit-color-after-a-cold-start) after deck and dining-room starts on Vulkan. The accelerated gallery check includes this test. Also cold-boot the interactive build with a dining-room save. |
| Movie playback | `make story`, `make story-quick RUN=film-a`, `make story-check RUN=film-b` | First build the local route, then run the short control and the six full streams on isolated PPSSPP sticks. Recheck with `make story-verify RUN=film-b`. Inspect drops, starvation and lag separately from stream integrity. |
| Movie alignment | `make story-reference RUN=sync-a` | Compare [clock-qualified Azahar excerpts](PARITY.md#drain-inspection-and-movies) to the audio, eye and selected delay for the galley and ending. Requires the local take and FFmpeg. |
| Loader changes or damaged rooms | `make recovery-check RUN=storage-a` | Three injected failures on isolated sticks. Keep the known good game file untouched. |
| Performance | `make profile-run RUN=timed-a`, `make soak-run RUN=steady-a` | Replay state, CPU and GE waits, memory, pages, missed refreshes and save timing. [Console tests](IMPLEMENTATION.md#physical-psp-protocol) use separate builds and evidence. |
| Inventory, movies or repository boundaries | `make audit`, `make movies` or `make source-check` | Exercise the affected pipeline directly. Keep image-dependent checks on the local machine. |

Use [episode setup](../README.md#episode-build-and-tests) for `IMAGE` and `PSPDEV`. Set `PPSSPP` to the PPSSPPSDL executable if it is outside the default macOS app location. Keep `CC` for host code. `PSP_CC` overrides only the PSP sub-builds. A toolchain change warrants rebuilding the affected objects and recording the SDK and compiler identity. Avoid deleting the whole build directory.

### Find the source of a difference

| Symptom | Trace through the project | Check first |
| --- | --- | --- |
| Wrong surface or prop | [Card](../tools/card.py) → [props](../tools/props.py) or [stage materials](../tools/surfaces.py) → [conversion](../tools/episode.py) → [world](../runtime/episode/world.h) | Verify the object is drawn and bound to the intended material. Compare its source preview with the converted texture before tuning light or color. |
| Wrong light, fog, gloss or alpha | [Zone reader](../tools/zones.py), [timelines](../tools/illumination.py), [palette](../tools/palette.py), [lighting](../runtime/episode/lighting.h) and [atmosphere](../runtime/episode/atmosphere.h) | Separate material identity, light UVs, grade, actor shading and blend order. Test at native size. |
| Missing room, stall or wrong map after a door | [Paging](../tools/pages.py) → [layout](../runtime/episode/pages.h) → [stream](../runtime/episode/stream.h) → [handoff](../runtime/episode/loading.h) | Check target pages, current protection, CRC, texture invalidation, prefetch completion and cancelled crossings. |
| Missing clothing, hair or contact | [Motion conversion](../tools/motion.py) → [rig](../runtime/episode/rig.h) → [animation](../runtime/episode/animation.h) → [skinning](../runtime/episode/skin.h) | Inspect the bind pose, part selection and alpha, then the same pose in motion. Check the per-frame skin buffer high-water mark for dropped submissions. |
| Wall crossing or disappearing geometry | [Movement and collision](../runtime/episode/game.h), [camera](../runtime/episode/camera.h), [geometry tests](../tests/geometry.h) | Reverse at the same corner. Check the actor position, camera and visible batches independently. [Route points](../runtime/episode/route.h) drive the chart and regression path. |
| Missed prompt, early contact or blocked assist | [Input](../runtime/episode/controls.h), [clock](../runtime/episode/step.h) → [combat](../runtime/episode/combat.h), [grapple](../runtime/episode/grapple.h), [partner](../runtime/episode/partner.h) | Compare live button edges with the [replay](../runtime/episode/replay.h). Reproduce the failed attempt in [encounter tests](../tests/encounter.h) before changing a window. |
| Kitchen flicker during aim | [Room origins](../tools/episode.py) → [surface order](../tools/surfaces.py) → [camera and prop transforms](../runtime/episode/display.h) → [gallery](../tools/gallery.py) | Compare `aim00` through `aim53`. Inspect the note and counter through the first three shots. Run the [surface reversal test](IMPLEMENTATION.md#galley-aim) before changing texture content. |
| Missing movie, audio drift or faulty skip | [Conversion](../tools/story.py) → [packet reader](../runtime/episode/movie_format.h) → [playback](../runtime/episode/movie.h) → [test stick](../tools/story_run.py) | Check clip ID, language, file alongside the PBP, sample count, queue, picture selection and return state. Use `build/stories/<run>/review.json` with the original session, raw pictures and memory trace. |
| Missing or repeated sound | [Cue list](../runtime/episode/sounds.inc) → [mixer](../runtime/episode/audio.h) → [focused recording](../tools/encounter_video.py) | Check event tick, mixer sample offset and PCM before evaluating encoded playback. |
| Inventory drift or bad restart | [Checkpoint records](../runtime/episode/save.h), [writer](../runtime/episode/saver.h), [host route tests](../tests/episode.c) | Truncate the newest disposable record and verify fallback to the prior generation. Check old records, ammo, lock state and the pre-fight retry inventory. |
| Unexplained comparison change | [Clock analysis](../tools/timing.py) → [reference extraction](../tools/reference.py) → [comparison](../tools/parity.py) → [review](../tools/review.py) | Confirm attempt, event, hashes, clock eligibility and input projection. Reproduce the failure with a [synthetic fixture](../tests/test_workflow.py). |

## 2. Establish the control before editing

Start with `git status --short --branch`. Write down the starting checkpoint, camera, inventory, command edges, expected event, failure path and visible acceptance criteria. Reuse an existing completed review if it represents the intended starting state. Otherwise run the following on the unchanged game.

```sh
make doctor
make host-check
make replay RUN=hatch-control
make review RUN=hatch-control
```

The review prints `build/reviews/<run>-<UTC>/review.json` last. Keep the **parent directory** of that file as the baseline. Each invocation creates a separate review. A run name consists of 1–64 letters, digits, underscores or hyphens and starts with a letter or digit. Omitting `RUN` on a capture generates a name. Reusing a capture name stops before launching PPSSPP.

After the change, repeat the route with a new name. In the example below, set `BEFORE` to the exact review directory printed above.

```sh
make host-check
make replay RUN=hatch-candidate
make review RUN=hatch-candidate BASELINE="${BEFORE:?Set BEFORE to the completed control review directory}"
```

Use `make replay-fight` for both runs if the change affects the encounter. The full route and focused replay use different starting inventories. Compare equivalent attempts. The interactive game and both replays must share the change.

**Existing captures.** `make review RUN=legacy` imports the old `build/memstick` full route without modifying it. It can provide a visual baseline. It has no recorded build identity and omits focused video. Old hand-made baselines containing `parity/report.json` and `memstick/*.raw` still work. The historical `build/encounter/pre` snapshot shares 17 views with the current take. Only the older `make parity` workflow selects that folder automatically.

## 3. Follow the evidence

Start with `build/reviews/<id>/review.md`. It links to the images and any focused clips, lists each timing difference with its Azahar speed and App FPS, and compares workload with the control when available. A separate PPSSPP table counts refreshes during the route combat trace and focused victory. Check longer frames against saves, fades and other events before drawing conclusions about pacing. Fill in the manual checklist and decision there. Leave untested items open. Keep the generated JSON and captures unchanged.

| Location | Contents | Use |
| --- | --- | --- |
| `build/take/` | Reviewed source video, CTM, native screenshots, positions, PTS and status readings | Preserve the originals. Use a new profile and output folder for another take. The annotations and input windows are take-specific. |
| `build/runs/<run>/capture.json` | Commit, dirty flag, runtime and converter digest, pack and EBOOT hashes, emulator hash, intended settings, capture hashes and results | Identifies what ran. A dirty run is useful during iteration. Retain the source diff separately if the experiment must be recreated. |
| `build/runs/<run>/memstick/` | Route, events, combat trace, raw frames and disposable test saves | Inspect `route.txt`, `events.csv` and `fight.csv`. Additional captures cover the chart, descent, bend, return and tables. |
| `build/runs/<run>/encounter/stick/` | Focused raw video, mixer PCM, traces and retry events when requested | Check `miss.csv` for held-button loss and retry. Keep its clock separate from the winning trace. |
| `build/reviews/<id>/parity/index.html` | Paired images, differences, local HUD intervals and any matched baseline views | Start with the affected event. Inspect both inputs before treating an error change as an improvement. |
| `build/reviews/<id>/graphics-audit/index.html` | Wipe and full PSP views, workload estimates, eDRAM and texture residency | Inspect all 480 × 272 visible pixels and compare with the 400 × 240 crop. Read `audit.json`, `trace.csv` and `views.csv` for causes. |
| `build/reviews/<id>/inspection.mp4` | Full drain cut with the PSP mixer audio | Compare the closed grate, glint, each line and fade with their own references. |
| `build/stories/<run>/review.json` and `build/movie-reference/<run>/review.json` | Movie samples, handoffs and timing evidence | Separate emulated playback from the original picture and audio offset. Keep the session and copies of the tested files. |
| `build/reviews/<id>/encounter/` | Focused side-by-side, held-input failure, PSP-only video and `verification.json` | Check cue order, contact, camera, partner clearance and the actual mixer stream in motion. |
| `build/reviews/<id>/review.json` | Input and output hashes, coverage, HUD measurements, workload and optional deltas | Completion marker for the automated checks. Record visual, manual and hardware decisions separately. |

The new workflow leaves the old `build/memstick`, `build/encounter/stick`, `build/azahar` and `build/parity` outputs alone. It regenerates clock tables next to each review and links the original local video. Keep the take available for playback. A review folder contains a copy of the route frames and logs needed by a future comparison. Preserve the capture too if you need to reconstruct clips. Avoid attaching any of these folders to an issue or a pull request.

### What stops a review

- **Wrong inputs.** Before launch, the runner checks that the interactive and requested replay EBOOTs are distinct and each embeds the exact current EP16 resident prefix and room archive. A named review also requires the recorded runtime, converter, pack, build and evidence hashes to match. Rebuild and capture a new name after a runtime or conversion change. Use a completed prior review for the comparison. Do not edit an old manifest.
- **Playback failure.** Check the per-EBOOT log. Require final room 6, completion, successful save reload, working audio, positive samples, ordered events, complete combat frames and nonuniform visible images. An incomplete run can leave diagnostic files without `capture.json`. Preserve them and retry under a new name.
- **Reference drift.** Verify both CTM and video identity, OCR and frame positions. Compare regenerated Cross inputs to both reviewed input fixtures. Investigate changed windows, press edges and attempts before updating a fixture. Never infer exposure time from an emulator slowdown.
- **Different simulation.** Resolve differences in room, HP or ammunition at a landmark, frame count or peak world triangles between the host probe and the full replay. Check replay commands and event origins before modifying the game. A host audit alone can print a mismatch for investigation. The strict review stops on it.
- **Coverage or timing failure.** Require all 35 events, valid raw images and the seven current HUD intervals within three simulation ticks. Focused runs also require agreement on event ticks, retry, support, contacts, sound and video lengths. A supplied baseline needs at least one identical Azahar image. Inspect the shared count and confirm the specific event under review matched.

Until `review.json` exists, treat the folder as a failed or partial analysis. Correct the cause and rerun the review. Use a fresh capture if the executed build or recording changed.

## 4. Port one interaction at a time

| Stage | Decision | Evidence to keep |
| --- | --- | --- |
| Observe | What is visible or audible on the supplied US revision? | Event ID, state and attempt, native still or PTS, clock flags and input edges. Leave unseen values blank. |
| Recover | Which objects and authored data account for it? | Archive, full internal path, type, occurrence, digest, material binding, layout and alternatives. Distinguish verified bindings from inferred channel roles. |
| Adapt | What will the PSP show, simulate and store? | Input mapping, state transition, failure, reverse travel, checkpoint, camera and streaming behavior. Mark intentional differences and unknowns. |
| Implement | What is the smallest shared change? | Failing fixture, converter and reader agreement, deterministic host tests, before/after memory and workload. Protect the previous path until the experiment passes. |
| Compare | Is it better at the same action phase? | Matched still, native view, motion, event trace, counterexample and review directory. Separate visual quality from timing. |
| Decide | Keep, revise or revert the experiment? | State the reason, outstanding manual and hardware checks, fallback and next controlled test. Update the relevant guide when behavior changes. |

### Worked example · chained deck hatch

The EP04 prompt submitted 89 untextured rectangles among 134 draws. EP16 submits the original door and two chain strips in three prop draws among 36 total. The [prop converter](../tools/props.py) resolves full MRL paths and uses a separate joint palette for the lock. Check duplicate names against the material binding and test the hinge from both sides. The [hatch investigation](GRAPHICS_OVERHAUL.md#2-first-visible-milestone--the-chained-hatch) preserves the original evidence.

Maintain the current PSP behavior while changing the graphics. At `lock` the route has ten rounds. Square spends one, Cross enters, and `landing` has nine. Test missing the lock, repeated input, exit, return and checkpoint reload. The recording shows several attempts and four rounds spent. That observation alone cannot set the required hit count. Capture a controlled second attempt before changing the rule.

Compare the plate lettering, lower strand, lock, highlights, contact, occlusion and prompt in a slow approach and two oblique views. Compare **total** draws separately from `prop_draws` and inspect the release sweep. Hold Triangle near the lock to test focus, then release during the animation. Verify no visible batch disappears when other actors are present.

### Stress scenes and limits

| Scene | First investigation | Regression to reject |
| --- | --- | --- |
| Deck and cargo | Source identity, mixed alpha, repeated UVs, portal and page overlap | Reversed lettering, stale texture after crossing, lock-state reset or a new save incompatibility |
| Lower passage | Both directions, corner reversals, camera obstruction, near clipping, seams and culling | A missing wall, walk-through, leaked pixels or stuck partner. Keep collision separate from render simplification. |
| Galley and grapple | Live input edges, failed and late escapes, wrist and foot contact, pose allocation, partner sight lines and mixer cues | Holding counts repeatedly, partner fires through the player, lost clothing, mistimed release, repeated audio or retry inventory drift |

Use [the current memory ledger](IMPLEMENTATION.md#pack-and-memory) for the current section. Plan for a PSP-1000 with 32 MiB main memory, a provisional 24 MiB application envelope including a 3 MiB margin, and 2 MiB GE memory. The current two 5650 buffers plus depth use 816 KiB at 512 stride. Keep the embedded pack inside the executable count. Include both sides of a portal, live uploads, frame arenas, audio, stacks and allocator overhead.

At 30 simulation ticks per second, a 100 ms difference is three ticks. The display, emulation speed, App FPS, video presentation timestamps and input polling each have independent clocks. Use [the timing rules](PARITY.md#separating-the-clocks). Compare counter-qualified spans within one attempt. A passing image count measures coverage. Keep the pre-input drain view, closed grate, two lines and fade separate. Exclude the older post-input `inspect` from baseline scores.

EP16 peaks at 11,512 of 12,288 skin slots and 1,828 of 2,304 enemy highlight slots. Investigate over 25,000 world triangles or 100 world draws before increasing scene cost. Review color space, camera, alpha, material and clipping before increasing texture resolution. Verify that lower submission cost improves the real critical path. For physical testing use [the measurement protocol](IMPLEMENTATION.md#physical-psp-protocol) and [hardware evidence](PSP_HARDWARE.md). Record actual model, clocks, memory high-water marks, audio underruns, input delay, vblank distribution and cold loads. Capture images separately from timed runs.

## 5. Close the change

Use the following short record in a local development note or a source-only change description. Keep private data and media out of Git.

```text
Change and event
Observed reference, attempt and confidence
PSP behavior preserved or intentionally adapted
Control and candidate identifiers
Checks run, paired views and HUD duration changes
Pack bytes, peak allocations and workload changes
Native image, motion, manual controls and physical PSP results
Decision, gaps, fallback and next test
```

Before committing, inspect `git status --short`, `git diff --check` and the staged diff. Use explicit source paths and `make source-check`. Keep [the Git safeguards](../README.md#source-only-checkout) active. For a new command, add a synthetic failure test and update `make help`. Keep live controls in README, capture details in PARITY, performance hypotheses in the hardware and graphics guides, and content scope in the port plan.

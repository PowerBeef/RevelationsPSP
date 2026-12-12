# Episode 1 capture and comparison

These links require the local recordings and generated reports. Game media stays off GitHub.

[Open the report](../build/parity/index.html) · [Winning run side by side](../build/encounter/comparison.mp4) · [Failed grab and retry](../build/encounter/missed.mp4) · [PSP alone](../build/encounter/psp.mp4) · [Full reference](../build/take/reference.mp4)

## Graphics review

Run `make graphics-audit` after preparing the comparison. The [graphics review](../build/graphics-audit/index.html) reads the existing landmark pairs, checks the source PNG and raw PSP frame hashes against the parity report and excludes stale or missing pairs. Use **Wipe** to inspect the same region, then **Full PSP** to see the native viewport before the comparison crop. FFmpeg enables the full-width view and source texture previews. The video time and simulation time have separate origins. Pose and action phase still need review, especially at the drain.

**Workload** and **Memory** also work without a recording. Host draw counts and estimated culling or residency changes cannot validate frame pacing. Keep the [physical tests and acceptance criteria](GRAPHICS_OVERHAUL.md) separate from capture runs.

## What the recording establishes

The complete recording runs 20 minutes 17 seconds from the menus through the first enemy's defeat and the following scene. It includes exploration, loading, failed attempts and retries. Both screens and the emulator counters are visible. The full file has quiet game audio. The two excerpts have 36 dB of gain. Playback speed is unchanged.

| Video time | Observation | PSP adaptation |
| --- | --- | --- |
| 01:12–01:19 | Deck, rail, stairs, crates | Keep turn points and compare framing. Two of these views have speed warnings. |
| 02:34–03:27 | The first hatch is chained. After the lock breaks the player still interacts with the door. Ammo goes from 10/15 to 6/15 over several attempts. | Square breaks the lock in range. Cross opens the hatch. The automated route spends one round. Four rounds in the recording do not establish a required cost. |
| 03:27–10:25 | Ammo remains 6/15 through the hold, passage, storeroom, lower passage, dining room and galley. | Carry inventory and lock state through transitions and saves. |
| 10:25–11:27 | Parker goes ahead toward the grate. The player looks around before triggering the drain scene. | Parker approaches a fixed lookout using walkable positions. Cross at the drain triggers the reveal. |
| 12:37–12:47 | Saving indicator as combat starts. First grab ends in death. The overlay was stale for part of the sequence. | Save at combat start. Do not use this failed attempt to recover a precise timeout. |
| 16:10.76–16:18.32 | A separate failed prompt is visible with usable counters. | Test a held Cross through the timeout, loss and retry on its own timeline. |
| 18:57–19:00 | Continue goes straight into combat with 6/15, followed by three shots. | Retry restores combat health, inventory and enemy state without replaying the drain scene. |
| 19:02–19:23 | Two successful escapes with an intervening swipe. | Tap Cross repeatedly. |
| 19:31.79–19:38.52 | A delayed third effort succeeds after a visibly longer struggle. | Allow a second opportunity after the short window closes. |
| 19:46–19:51 | Parker aims from the far side while Jill fights at close range. The enemy collapses. | Reposition for sight lines. Support damage and the nonlethal cap are provisional. |
| 20:04 | Post-fight scene with Parker and Jill. | The prototype ends with a completion banner and checkpoint. |

## Grab inputs

The first attempt held R and Y for a long interval before a short late burst. Later attempts escaped. The [input movie](../build/take/episode1.ctm) contains 562,968 records, including 281,091 pad polls. The [export](../build/take/inputs.csv) preserves all devices. We count each off-to-on edge once, ignoring continued holds. The following bursts use screenshot log times as approximate boundaries. Both include gameplay outside the prompts. Adjacent X inputs are a confounding variable.

| Full-run offsets in seconds | Inclusive pad polls | Y presses | X presses | Approximate Y rate |
| --- | --- | ---: | ---: | ---: |
| 1139.49–1144.51 | 259926–261086 | 35 | 35 | 6.97/s |
| 1147.23–1169.28 | 261717–266860 | 156 | 156 | 7.07/s |

The first successful prompt appears around **19:02**, with a kick around **19:06**. The second appears around **19:19.2** and disappears around **19:22.4**. The corresponding status samples show 98–100% speed at 29–30 game FPS for the first and 99–100% at 30 game FPS for the second. See [burst measurements](../build/take/qte.csv) and [time intervals](../build/take/timing.csv). The 29-second excerpt starts at 18:57.

The [input projection](../tools/encounter.py) interpolates between screenshot brackets and extrapolates the last poll rate beyond 1169.28 s. The replay uses [Y edges relative to each prompt](../runtime/episode/grab_inputs.inc) and [X edges outside prompts](../runtime/episode/action_inputs.inc) as Cross input. The latter include attempts that miss or arrive during recovery. Treat this mapping as an estimate. The alternating X and Y inputs leave the original Y-only threshold unknown.

PSP counts distinct presses. The [grapple code](../runtime/episode/grapple.h) checks for 18 presses at tick 99. Otherwise 23 cumulative presses allow escape from tick 200 through tick 226. Tick 227 starts defeat. These are tuning choices based on the visible motion lengths and the recorded bursts. The replay registers 19, 23 and 30 presses. The last projected press at tick 201 falls after the third escape. Holding Cross registers once and fails. A fresh press after defeat restores the combat checkpoint.

## Measured encounter intervals

The [HUD probe](../build/azahar/encounter.json) classifies 6 → 5 → 4 → 3 in the ammunition counter and groups flashes of the Y prompt using the video's presentation timestamps. The start and end of a prompt are its first and last visible positive matches. Screen updates and icon blinking limit precision. Each interval must have continuous usable clock readings. The first seven rows are the automated checks, with a tolerance of three PSP ticks (100 ms).

| Interval | Azahar seconds | PSP seconds |
| --- | ---: | ---: |
| First to second shot | 0.640 | 0.633 |
| Second to third shot | 0.630 | 0.633 |
| First shot to first prompt | 4.170 | 4.200 |
| First prompt | 3.318 | 3.300 |
| Second prompt | 3.283 | 3.300 |
| Second release to third prompt | 9.385 | 9.400 |
| Third prompt | 6.732 | 6.667 |
| Failed prompt on a separate attempt | 7.563 | 7.567 |
| Opening shot to final recoil, visual estimate | 51.950 | 51.833 |
| Opening shot to enemy on floor, visual estimate | 53.020 | 53.033 |

The [audio probe](../tools/match_cue.c) matches the first 100 ms of converted cues against the recorded soundtrack. The three opening sounds agree with the ammunition changes within 100 ms. Subsequent matches include four pairs 0.6991–0.6992 s apart. Parker's four pairs in this PSP run are 21 ticks apart within each pair. The individual firing times differ. The mix does not establish who fired or how much damage landed. Parker turns, repositions and reacquires a clear lane when Jill obstructs him. He cannot finish the fight.

There were 40 candidate close-attack sounds and 40 PSP swing cues. For the 34 consecutive gaps between 0.3 and 0.9 seconds in each run, the medians were 0.5691 and 0.5667 s respectively. A single PSP motion lasts 22 ticks. Repeated presses can chain at 17 ticks. Contact is tested at tick 9, three ticks after the swing sound. The [focused trace](../build/encounter/stick/fight.csv) shows ten contacts. The original hit count, damage, AI rules and exact clip selection are unverified.

## Separating the clocks

- **Emulation speed** compares emulated time with real time. **App FPS** counts the game's frames. The [Azahar statistics implementation](https://github.com/azahar-emu/azahar/blob/2127.1/src/core/perf_stats.cpp) also records system-frame processing costs. The native CSV has 71,867 samples and covers a different span than the video. Do not invert those costs to estimate game FPS.
- **Recording** contains 69,035 variable-rate video frames with [presentation timestamps](../build/take/video_pts.txt). The window capture limit was 60 Hz. At 30 game FPS several captured frames can show the same game image. The largest adjacent presentation gap was about 57 ms. This alone cannot rule out duplicated images or a frozen emulator.
- **Overlay measurement** reads 1,106 status observations from quarter-second samples. The readout describes the preceding update. A status change can be localized only to the sampling interval plus UI latency. The [analyzer](../tools/timing.py) excludes missing readings, updates outside 0.75–1.25 s, inconsistent counter advances, video gaps over 100 ms, speeds outside 98–102% and game FPS outside 28–32. These are review thresholds chosen for this route. A low game FPS at full speed warrants investigation separately from emulation slowdown.
- **Timing quality** passed those checks for about 882 seconds, including all 56 seconds from 18:57 to 19:53. The 11:49–12:44 status gap is excluded. A reading at the end of a stale interval cannot characterize the entire gap. Flags overlap. A passing interval can still contain a pause, loading screen or cutscene.
- **PSP time** advances at 30 simulation ticks per second. The full route includes automated movement, a map test and fades. Compare local intervals within the same attempt. The focused video is aligned once at the first shot and encoded at 30 fps with the PSP mixer audio. No per-event retiming is applied. In the reviewed PPSSPP run 1,619 of 1,620 winning frames took two display refreshes. Frame 1,608 took four at the victory save. [Capture checks](../build/encounter/verification.json) record that delay separately. Hardware throughput remains unmeasured.

## Reproduce the report

Use a host C compiler, Python 3.10+, FFmpeg, ffprobe and the [PSPDEV setup](../README.md). Use PPSSPP 2.0 in PSP-1000 mode with software rendering. Keep both emulator profiles separate from regular saves. Each replay overwrites its own captures. The focused replay needs about 600 MiB for raw frames and sound, plus space for encoded video. For a new isolated profile copy just the test stick's `PSP/SYSTEM/ppsspp.ini` and `controls.ini` into its own `PSP/SYSTEM` folder. Verify `PSPModel = 0` and `SoftwareRenderer = True`.

Run the builds and replays from the project root. Wait for each PPSSPP instance to exit before starting the next.

```sh
make episode-test test parity-test
make episode episode-smoke encounter-smoke
EMU=/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL
"$EMU" --windowed --pause-menu-exit --memstick "$PWD/build/memstick" "$PWD/build/episode-smoke/EBOOT.PBP"
make reference-report
"$EMU" --windowed --pause-menu-exit --memstick "$PWD/build/encounter/stick" "$PWD/build/encounter-smoke/EBOOT.PBP"
make encounter-videos
```

1. Inspect the full [route result](../build/memstick/route.txt) and [event log](../build/memstick/events.csv). Expect room 6, completion, a validated save reload, audio and a positive sample count. The full route carries nine rounds into combat.
2. `make reference-report` verifies the CTM hash, recomputes clock flags and audio matches, checks both generated input sequences and extracts the [annotated landmarks](take.csv). It requires 31 visual pairs (13 native PNGs and 18 video crops) and the seven HUD intervals. The player flags excluded intervals. The screenshot offsets remain approximate.
3. The focused run starts with six rounds to mirror the retry. It tests a held Cross through defeat and a successful retry, then exports continuous frames, a stereo mixer stream, [failure events](../build/encounter/stick/miss.csv) and [winning events](../build/encounter/stick/events.csv). The two attempts have separate clocks. `make encounter-videos` checks input edges, contact frames, partner clearance, save reload, trace continuity, raw event images, video frame counts and audio durations. It also checks that the focused event ticks still match the full route. `make parity` refreshes the report from existing data.

For other takes supply matching reference files and an event CSV to [parity.py](../tools/parity.py). Use `event` as the key. Leave unobserved fields empty. The optional `seconds` field is only for aligned game time. `video_seconds` provides a seek position and never enters the gameplay delta. The stricter `--require-complete` gate remains unmet until all views have aligned game times.

The report crops PSP stride padding, removes 13 visible pixels on each side and scales to 400×240. It masks 32 rows at the top and bottom for mean absolute RGB error, PSNR, luma, edges and dark-pixel counts. Use `--margin 0` for the full HUD. The displayed images keep the HUD. Differences include camera pose, framing, lighting, animation and intentional adaptation. The [JSON](../build/parity/report.json) contains source hashes. The pair count measures coverage only.

### Compare PSP builds

The [grab comparison](../build/parity/struggle-progress.png) shows the earlier PSP build, the current build and Azahar from left to right. Both PSP frames are 48 ticks into a prompt. The older replay had one grab. The new frame shows the second of three, matching the 3DS attempt. The Azahar frame comes from 19:20.80 at 99% speed and 30 App FPS. The new framing brings Jill and the Ooze together, though camera angle, highlights and hand placement still differ.

To retain a baseline before running another full replay, copy `build/parity/report.json` and the corresponding `build/memstick/*.raw` to a fresh folder under `parity/` and `memstick/` respectively. Run `make parity BASELINE="path to snapshot"`. Make uses `build/encounter/pre` automatically when its report exists. Use `make parity BASELINE=` to skip it. No saves are required.

The harness compares an event only when both builds used the identical Azahar image. It verifies the older PSP framebuffer hash, then computes both errors under the current crop and mask. This snapshot shares 17 reference images. The masked mean absolute RGB error for the struggle fell from 37.898 to 31.738. Inspect the frames alongside the result. Differences in player input, animation phase and lighting can all affect this number.

## Record another take on this Mac

Use an isolated copy of the initial profile and a new output folder. Keep the supplied [US revision](inventory.json), game saves and media local. The reference used [Azahar 2127.1 macOS arm64](https://github.com/azahar-emu/azahar/releases/tag/2127.1), Old 3DS, 100% CPU clock, JIT, Vulkan, 1× resolution, no stereo, hardware shaders, SPIR-V, disk cache on and asynchronous shader compilation off. These settings were effective here. [Renderer notes](https://github.com/azahar-emu/azahar/discussions/1131) and [community observations](https://github.com/azahar-emu/azahar/discussions/1849) give additional context.

The built-in video dump failed to initialize with WebM and produced no useful video in the FFV1 pilot. Use the app bundle with [input recording](https://github.com/azahar-emu/azahar/blob/2127.1/src/core/movie.cpp) and the external [ScreenCaptureKit recorder](../tools/azahar_record.swift) on macOS 15+. Enable frame-time logging, the English status bar, visible speed and App FPS, and a writable screenshot folder. Set AZAHAR_APP to the app bundle and TAKE to a fresh absolute profile path. The local game.cci link points to the unmodified supplied file.

```sh
swiftc -O -parse-as-library tools/azahar_record.swift -o build/record-azahar
swiftc -O tools/azahar_overlay.swift -o build/overlay
open -n --env HOME="$TAKE" "$AZAHAR_APP" --args -w -r "$TAKE/episode1.ctm" "$PWD/build/azahar-home/game.cci"
# Once the game window title is visible
build/record-azahar "$TAKE/reference.mp4"
```

The recorder requires one matching game window and captures its audio without the microphone. In a second terminal with the same TAKE value, run `touch "$TAKE/reference.mp4.stop"` after the scene. Wait for the recording to finalize. Use Emulation → Stop, confirm that the movie has saved, then quit the app. A direct quit during the earlier dump pilot crashed on shutdown. The recorded run exited cleanly with this sequence.

For this 1706×1086 window and English status layout use the following commands. Check the crop and adjust it if the window dimensions, scale or language change.

```sh
python3 tools/inputs.py "$TAKE/episode1.ctm" "$TAKE/inputs.csv"
ffprobe -v error -select_streams v:0 -show_entries frame=best_effort_timestamp_time -of csv=p=0 "$TAKE/reference.mp4" > "$TAKE/video_pts.txt"
ffmpeg -v error -i "$TAKE/reference.mp4" -an -vf 'fps=4,crop=950:64:338:ih-64' -pix_fmt gray -f rawvideo - |
  python3 tools/timing.py strips "$TAKE" > "$TAKE/strips.raw"
build/overlay < "$TAKE/strips.raw" > "$TAKE/readings.txt"
python3 tools/timing.py analyze "$TAKE"
```

Keep a copy of the pre-run save for input playback tests. Check every landmark for divergence before using a replay as a timing reference. New takes need their own screenshots, anchor times and button ranges.

# Episode 1 implementation

EP16 identifies the local pack format for the seven-room route. The measurements below cover the opening deck through the first galley encounter. Physical PSP validation remains open.

[Build and controls](../README.md#episode-build-and-tests) · [Development workflow](DEVELOPMENT.md) · [Reference evidence](PARITY.md) · [Hardware research](PSP_HARDWARE.md)

## Pack and memory

[The episode converter](../tools/episode.py) reads the supported US Rev. 00 image and builds one logical pack. The PSP build embeds a resident prefix in the program and places the room pages in the PBP's PSAR section. Keep the complete EBOOT together when moving a build. A change to the layout needs matching updates to the converter, readers, build dependencies, pack identity and tests.

The [private demo](../README.md#private-playtest-demo) also supports a game ISO. Its `PSP_GAME/SYSDIR/EBOOT.BIN` is a separate PSP module with the same resident prefix. It reads the same page data from offset zero of `disc0:/PSP_GAME/USRDIR/ROOMS.BIN`. The movie reader resolves all three siblings from that archive path. Saves stay under `ms0:/PSP/SAVEDATA/REVE02DEMO` in both demo formats. [The exporter](../tools/demo_iso.py) checks the pack split, executable, movie identities and exact disc file list before saving the checksum. The layout follows [PPSSPP’s game loader](https://github.com/hrydgard/ppsspp/blob/master/Core/PSPLoaders.cpp) and [disc type detection](https://github.com/hrydgard/ppsspp/blob/master/Core/Loaders.cpp). Physical ISO loader compatibility remains untested.

Both [EBOOT](../tools/demo.py) and [ISO](../tools/demo_iso.py) verification read the indexed fields in `PARAM.SFO`. They check bootability, title, ID, memory mode and launch category. The EBOOT uses `MG` and must contain its own room archive reader. The ISO uses `UG` and must reference the disc archive. Matching the pack and demo save slots alone cannot distinguish these two programs. The exporter also checks for all three movie names in the executable.

| Allocation | EP16 size | Lifetime and ownership |
| --- | ---: | --- |
| Resident prefix | 5,738,688 bytes | Part of the program, including collision, poses and cues |
| Streamed archive | 16,518,528 bytes | On storage, 45 pages with CRC32 checks |
| Room arena | 8,412,416 bytes | Main RAM shared by resident room pages and incoming data |
| Two color buffers and depth | 816 KiB | GE memory, 512 stride × 272 rows × 2 bytes per buffer |
| Five hot texture chains | 861 KiB | GE copies within an 896 KiB budget, including the 42 KiB suit mask |

The two pack sections total **22,257,216 bytes** on disk before program and container overhead. Count the resident prefix once in the executable. The GE copies retain their sources in main RAM. The listed GE allocations leave 371 KiB of 2 MiB. Track work buffers, stacks, audio, checkpoints, allocator overhead and system reservations separately. The PSP-1000 target has 32 MiB of main RAM. The [planning budget](GRAPHICS_OVERHAUL.md#proposed-psp-1000-arenas) reserves a 3 MiB margin. Measure the minimum free memory and largest free block on the device.

[Page construction](../tools/pages.py) checks which rooms can overlap. The [runtime loader](../runtime/episode/stream.h) reads in 32 KiB chunks and prepares neighboring pages while retaining the active room. A transition can wait for missing pages. Test a fast reversal at a hatch and a save during loading. Run `make recovery-check` for the fault cases before accepting changes to the archive or loader.

### Conversion and rendering

- [Props](../tools/props.py) resolves the hatch mesh, material dependencies and animation separately. The chain and lock use two strips with 1,122 vertices and 41 samples across 13 joints. The hinged leaves have six placements along the route. Verify the closed, released and return views.
- [Surfaces](../tools/surfaces.py), [palettes](../tools/palette.py), [lighting](../tools/illumination.py) and [zones](../tools/zones.py) prepare batches and visibility data for the fixed-function renderer. Test overlays and surfaces behind the camera near plane as well as opaque geometry.
- [Motion conversion](../tools/motion.py) supplies the poses used by [skinning](../runtime/episode/skin.h). The renderer adds contact shadows and material passes. The suit reflection is enabled by default. Compare it with the matte build before changing the texture or vertex budgets.

### Suit color after a cold start

In PPSSPP 2.0 with Vulkan, loading a dining-room checkpoint could leave bright blue and white blocks on Jill's shoulder, back and belt in the galley. The same camera and pose looked correct after starting on deck. The defect occurred in the EBOOT and ISO. Forcing each mip level separately isolated the problem to the 256 × 256 level of `pl1010_skin_BM`. The 512 × 512 and 128 × 128 levels rendered correctly. The staged texture bytes matched the pack and turning off the reflection left the defect visible.

[The renderer](../runtime/episode/display.h) submits the suit texture chain before the room textures on the first scene after [staging](../runtime/episode/stream.h). A bind alone can be deferred until a draw, so a one-pixel sprite triggers the upload before the normal clear. This keeps the original mip levels and material passes. The underlying cause inside the emulator has not been confirmed.

Run `make gallery-suit-check RUN=suit-a` with a fresh name. [The fixture](../runtime/episode/gallery.h) starts on deck and in the dining room on separate sticks, then renders the same three galley poses. `make gallery-accelerated-check` includes this check with a `-suit` suffix. Use `DEFER_LEAD_MAP=1` with a separate run name to reproduce the previous order. A nonzero count fails the check. Compare the deck control with the new deck frames as well, since two identical incorrect frames would also pass.

| PPSSPP 2.0 Vulkan, 480 × 272 | Standing | Walking | Settled |
| --- | ---: | ---: | ---: |
| Previous order, visible pixels that differed by starting room | 5,104 | 4,740 | 4,433 |
| Early submission, visible pixels that differed by starting room | 0 | 0 | 0 |

The original deck-start frames were unchanged. Separate local checks matched each pair at 1× and 2× with the PSP-1000 profile and 1× and 3× with the Slim profile. These comparisons use the visible 480 × 272 pixels returned by the game at each internal resolution. The same poses still need a hardware check.

### Galley aim

Start at the galley combat checkpoint with 6/15 in the focused replay. Compare the note on the refrigerator at left and the backsplash above the counter at right as the camera moves into aim. The old build alternated which nearly overlapping surface won the depth test. This also happened with all room cells drawn. Moving the near plane from 0.105 m to 0.38 m obscured the hands. Changing material order alone left unstable surfaces.

[Conversion](../tools/episode.py) now bakes lighting and collision in stage coordinates and stores render vertices relative to a fixed origin per room. The galley uses (0, 136) in X/Z. [The renderer](../runtime/episode/display.h) subtracts that origin from the eye, target, actors, props and effects. [World submission](../runtime/episode/world.h) moves the view planes into each mesh's space and translates the adjacent room during a crossing. Gameplay, collision, save coordinates, lens and near plane are unchanged. [Material order](../tools/surfaces.py) resolves equal depths by drawing the galley shell, appliances and labels in order. Opaque moving props precede room batches. Decals still use their own pass.

The [gallery](../tools/gallery.py) captures 54 successive poses. The first 51 keep the same camera mode. At each screen pixel the test counts three-frame sequences where a surface changes and immediately returns. It measures the note region, backsplash and whole world independently of characters, flash and HUD. The last three shoulder views still participate in the full image comparison. Counts include legitimate movement along edges and do not measure frame rate.

| PPSSPP at 480 × 272 | Note area in pixels | Reversals near note | Above counter | Entire view | Peak in one triple |
| --- | ---: | ---: | ---: | ---: | ---: |
| Before, software | 1–324 | 1,852 | 18,832 | 72,280 | 5,288 |
| EP16, software | 286–324 | 2 | 38 | 308 | 21 |
| EP16, accelerated | 286–322 | 3 | 36 | 179 | 13 |

**Additional Playtest 02 evidence.** The saved study in `build/overhaul/ep16/matrix/` covers 14 starting positions and four moving approaches with 6/15 rounds. Each control and candidate run on software and Vulkan contains 918 frames. The folder named `metal` used Vulkan. All four position logs matched. Each run has 887 first-person frames and 851 valid triples within the same case and camera mode. For the projected interior of the refrigerator note, the software control showed interference in 456 of 868 visible frames. The candidate showed zero. Both Vulkan runs showed zero. This separate measurement uses visible frames, while the table counts pixel reversals.

Use `build/demo-checks/EP16-Playtest-02/` for `note-results.json`, `sweep-results.json` and `inspect_sweep.py`. Check the view's eye and focus in `positions.csv`, the 38° vertical field of view and the surface IDs in `surfaces.txt` against [the texture study](../tools/texture_study.py). Reproject stationary surfaces across the camera movement before interpreting remaining reversals. The helper scripts and raw captures are private. Their original output paths may already exist.

The table contains local measurements of one matched shot sequence. See the [PSPSDK GU API](https://pspdev.github.io/pspsdk/group__GU.html) for depth and texture state. Test the first-person transition and free aim on the console LCD.

### Lower passage and visibility

A one-pixel crack appeared at (149, 186) during the lower-passage sweep on ticks 1177–1187. Adjacent materials shared a straight edge but subdivided it at different positions. `align_seams` splits those axis-aligned edges at the union of exact endpoints before building the room cells. Each side keeps its own interpolated UVs and light. The repair adds 562 source triangles and 16,896 archive bytes. It leaves the arena size and collision data unchanged.

The reference build submits every rejected span separately in its original order so visible batches retain the same boundaries and mip sampling. Both gallery builds use the same transform code. `geometry.txt` records the source triangle count, submitted count, replaced triangles and generated triangles for each view. The comparison reconstructs the pre-clip counts and requires the full reference to submit every source triangle and both builds to agree on clipping. The optimized gallery used 1,508,406 of 5,342,612 source triangles across the 229 views. Check color and surface labels separately.

### Inspection and optional movies

The room archive includes a drain cover with its own placement. The resident inspection table supplies the prop and two English lines. The [inspection](../runtime/episode/combat.h) lasts 174 ticks, including the two voices, a glint and a fade. See [the reference observations](PARITY.md#drain-inspection-and-movies) for the timing limits.

`make story` converts three optional local movies. [The converter](../tools/story.py) reads each MOFLEX from a seekable file, selects the odd image in each pair and combines it with the English event audio and timed captions. Each [RVM1 file](../runtime/episode/movie_format.h) has a 64-byte header, 128-byte caption records and a sequence of 16-byte packet headers followed by 1,470 stereo PCM sample pairs and up to 65,536 bytes of baseline JPEG. Header, captions and payloads have separate CRC checks. A black lead or final held picture can have audio without an image. The three files total 82,924,605 bytes, separate from the pack and the EBOOT.

[Playback](../runtime/episode/movie.h) loads the [AV module](https://pspdev.github.io/pspsdk/psputility__avmodules_8h.html) and uses the [SDK JPEG decoder](https://pspdev.github.io/pspsdk/pspjpeg_8h.html). A temporary ten-packet ring feeds stereo audio at 44,100 Hz. Submitted samples minus the queued channel remainder select the picture and captions. The renderer fits 400 × 240 into 454 × 272 with 13-pixel side bars. Start pauses and resumes, Cross skips. Playback freezes simulation and clears the input transition on return. Missing files are optional. A failed read or decode returns to play with a warning.

A fresh game plays the introduction. The inspection hands off to the galley movie before publishing the combat checkpoint. Victory saves before the ending. Loading a combat or completion checkpoint skips past the movie. Replay and profiling builds omit playback to keep gameplay ticks comparable.

`make story-quick RUN=short-01` exercises interruption and skip. `make story-check RUN=films-01` also plays the three route files, the long, common-track and recap fixtures. Use `make story-verify RUN=films-01` to recheck a saved run. Keep the results under `build/stories/` private. [The runner](../tools/story_run.py) verifies the audio and picture evidence, intentional fault, return to gameplay and cold checkpoint reload. Use `make story-reference RUN=sync-01` for the independent 3DS comparison.

## Telemetry and timing

[The fixed clock](../runtime/episode/step.h) accumulates elapsed microseconds at 30 simulation ticks per second. Timestamped controller samples enter a 64-entry queue. A press and release can occur between presentations. Read each edge at the correct tick and deliver one-shot cues before the next update. Up to four batches of two ticks can run before presentation. Outstanding gameplay time carries forward. Deliberate waits and pauses have separate handling.

[The profiler](../runtime/episode/telemetry.h) records simulation, submission, synchronization, storage, audio progress, input age, memory and vblanks. Format 4 uses 384-byte samples in three 128-sample pages. A writer drains the pages asynchronously. Check log completion and the build tag before comparing distributions.

Run these experiments separately from screenshot capture, using a fresh name per experiment.

```sh
make profile-run RUN=route-01
make material-study RUN=materials-01
make profile-study RUN=skinning-01
make soak-run RUN=endurance-01
```

Inspect `frames.csv` and `metrics.json` under `build/profiles/`. The material study produces `materials-01-matte` and `materials-01-suit`. Compare matching route outcomes first. [The report](../tools/profile_report.py) subtracts intentional idle time from the ready interval. A fence wait measures outstanding work at the synchronization point. An audio gap flags delayed mixer progress and needs a listening check. Review explicit waits, failed transitions and unexpected stalls separately.

## Measurements

The EP16 host audit counted submissions over a scripted route of 4,389 presentations. The additional 114 presentations over EP15 come from the longer inspection before combat. Optional movies run outside this clock. Run `make graphics-audit` and inspect `build/graphics-audit/index.html`. The archived [EP04 study](GRAPHICS_OVERHAUL.md) provides the earlier control. The camera and visibility decisions changed between builds. Check visible coverage alongside these counts.

| Host measurement | EP04 | EP16 |
| --- | ---: | ---: |
| Total draws at the first lock prompt | 134 | 36 |
| World triangles, 95th percentile | 42,842 | 12,564 |
| World triangles, peak | 48,966 | 19,604 |
| World draws, 95th percentile | 141 | 66 |
| World draws, peak | 180 | 91 |

EP16 used three prop draws at the lock prompt. Peak usage reached 11,512 of 12,288 skin slots, 1,828 of 2,304 enemy highlight slots and 366 of 4,096 clipping slots. The route recorded no geometry fallback. These observations cover the scripted camera path.

The earlier EP15 local PPSSPP material runs used software rendering at 1×, the PSP-1000 profile and emulated 333 MHz CPU and 166 MHz bus clocks. Both completed the same route with 4,275 presentations at two emulated vblanks each. Neither log reported errors or mixer progress gaps over 35 ms.

| PPSSPP measurement | Matte | Suit reflection |
| --- | ---: | ---: |
| Actor phase, 95th percentile | 4,672 µs | 5,126 µs |
| Ready interval, 95th percentile | 5,846 µs | 6,181 µs |
| Peak display list | 15,564 bytes | 15,736 bytes |

These are single emulator runs per variant. They establish a reproducible workload. Console frame pacing, storage latency, sound and sustained performance still need device measurements.

## Visual regression

1. Run `make gallery-check RUN=rooms-01` to compare 229 native color views with and without cell rejection. Run `make gallery-coverage-check RUN=ids-01` separately to compare surface labels. Repeat both with `ACCELERATED=1` and fresh names. Keep the [PPSSPP rendering settings](https://www.ppsspp.org/docs/settings/graphics/) identical within each pair. Inspect decals, door edges and thin geometry. The label pass isolates world coverage and omits actors and effects.
2. Run `make replay-fight RUN=scene-01`, `make replay-check RUN=scene-01` and `make review RUN=scene-01` with the [local reference take](PARITY.md). Review motion, contact and framing in the clips as well as the 35 matched pairs. The seven HUD intervals use a three-tick tolerance. Inspect the pre-input prompt, grate, call, reply and dimming separately.
3. Keep recording timestamps, emulation speed, application FPS and simulation ticks distinct. Use the reference guide's 98–102% speed and 28–32 FPS checks. Inspect the selected intervals for stalls and retries before drawing timing conclusions.

## Physical PSP protocol

**Pending.** No physical PSP was available for these measurements. Build a private kit with a fresh name and verify it before copying any files.

```sh
make device-kit RUN=local-01
make device-verify RUN=local-01
```

For movie coverage use `make device-story-kit RUN=films-02` followed by `make device-verify RUN=films-02`. Keep all three `.RVM` files in `RevEpisode1`. Check start, pause, resume, skip, audio drift, return to live control and suspend on the console. The emulator's simulated interruption cannot establish power-cycle behavior.

Use a homebrew-capable PSP-1000 and a separate test stick. Preserve existing game folders and saves. Copy only the desired folders from `build/device/local-01/PSP/GAME/` into `PSP/GAME/`. The kit embeds converted game data and must stay private.

| Folder | Test |
| --- | --- |
| `RevEpisode1` | Live play with `REVE02` saves |
| `RevTrace` | Instrumented live play. Press Start, then Select to close the log and exit |
| `RevBench` | One scripted route and final checkpoint check |
| `RevLite` | Compact player mesh |
| `RevRAM` | Hot texture copies disabled |
| `RevMatte` | Additional suit reflection disabled |
| `RevSoak` | Five routes in one process. Allow about 12 minutes and 10 MiB of free log space |

Recording builds use `REVE02TEST`. Record model, firmware, clocks, storage, power, run order and cold or warm start. Alternate the order across five paired trials per comparison. Keep cold and warm trials separate. Repeat under battery and AC power. Check analog control, rapid taps, audio, LCD legibility, both directions through hatches, defeat, checkpoint reload and suspend/resume manually.

Return to the system menu before accessing the stick. Keep the original `PSP/REVTRACE/T*.BIN` files. Substitute the actual values and log path when importing with [the device tool](../tools/device.py).

```sh
python3 tools/device.py ingest --kit local-01 --run cold-01 --source console \
  --model "PSP-1000 and firmware" --storage "stick model and capacity" \
  --power "battery" --context "cold start, trial 1, observations" \
  "/path/to/PSP/REVTRACE/T0000000.BIN"
```

Use `--source PPSSPP` for emulator traces. For the endurance test, target at least ten minutes of gameplay, 99% of presentations within two vblanks, no unplanned gap over 100 ms, a 95th-percentile ready interval below 30 ms, at least 3 MiB free and a 95th-percentile door wait below two seconds. Report planned waits and every failed transition. Retain the trace, build identity and manual observations with the result.

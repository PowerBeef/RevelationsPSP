# Episode 1 implementation

EP15 identifies the local pack format for the seven-room route. The measurements below cover the opening deck through the first galley encounter. Physical PSP validation remains open.

[Build and controls](../README.md#episode-build-and-tests) · [Development workflow](DEVELOPMENT.md) · [Reference evidence](PARITY.md) · [Hardware research](PSP_HARDWARE.md)

## Pack and memory

[The episode converter](../tools/episode.py) reads the supported US Rev. 00 image and builds one logical pack. The PSP build embeds a resident prefix in the program and places the room pages in the PBP's PSAR section. Keep the complete EBOOT together when moving a build. A change to the layout needs matching updates to the converter, readers, build dependencies, pack identity and tests.

| Allocation | EP15 size | Lifetime and ownership |
| --- | ---: | --- |
| Resident prefix | 5,654,016 bytes | Part of the program, including collision, poses and cues |
| Streamed archive | 16,320,512 bytes | On storage, 45 pages with CRC32 checks |
| Room arena | 8,231,296 bytes | Main RAM shared by resident room pages and incoming data |
| Two color buffers and depth | 816 KiB | GE memory, 512 stride × 272 rows × 2 bytes per buffer |
| Five hot texture chains | 861 KiB | GE copies within an 896 KiB budget, including the 42 KiB suit mask |

The two pack sections total **21,974,528 bytes** on disk before program and container overhead. Count the resident prefix once in the executable. The GE copies retain their sources in main RAM. The listed GE allocations leave 371 KiB of 2 MiB. Track work buffers, stacks, audio, checkpoints, allocator overhead and system reservations separately. The PSP-1000 target has 32 MiB of main RAM. The [planning budget](GRAPHICS_OVERHAUL.md#proposed-psp-1000-arenas) reserves a 3 MiB margin. Measure the minimum free memory and largest free block on the device.

[Page construction](../tools/pages.py) checks which rooms can overlap. The [runtime loader](../runtime/episode/stream.h) reads in 32 KiB chunks and prepares neighboring pages while retaining the active room. A transition can wait for missing pages. Test a fast reversal at a hatch and a save during loading. Run `make recovery-check` for the fault cases before accepting changes to the archive or loader.

### Conversion and rendering

- [Props](../tools/props.py) resolves the hatch mesh, material dependencies and animation separately. The chain and lock use two strips with 1,122 vertices and 41 samples across 13 joints. The hinged leaves have six placements along the route. Verify the closed, released and return views.
- [Surfaces](../tools/surfaces.py), [palettes](../tools/palette.py), [lighting](../tools/illumination.py) and [zones](../tools/zones.py) prepare batches and visibility data for the fixed-function renderer. Test overlays and surfaces behind the camera near plane as well as opaque geometry.
- [Motion conversion](../tools/motion.py) supplies the poses used by [skinning](../runtime/episode/skin.h). The renderer adds contact shadows and material passes. The suit reflection is enabled by default. Compare it with the matte build before changing the texture or vertex budgets.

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

The host audit on 2026-12-12 counted submissions over a scripted route of 4,275 presentations. Run `make graphics-audit` and inspect `build/graphics-audit/index.html`. The archived [EP04 study](GRAPHICS_OVERHAUL.md) provides the earlier control. The camera and visibility decisions changed between builds. Check visible coverage alongside these counts.

| Host measurement | EP04 | EP15 |
| --- | ---: | ---: |
| Total draws at the first lock prompt | 134 | 36 |
| World triangles, 95th percentile | 42,842 | 12,488 |
| World triangles, peak | 48,966 | 19,604 |
| World draws, 95th percentile | 141 | 66 |
| World draws, peak | 180 | 91 |

EP15 used three prop draws at the lock prompt. Peak usage reached 11,512 of 12,288 skin slots, 1,828 of 2,304 enemy highlight slots and 366 of 4,096 clipping slots. The route recorded no geometry fallback. These observations cover the scripted camera path.

The two local PPSSPP material runs used software rendering at 1×, the PSP-1000 profile and emulated 333 MHz CPU and 166 MHz bus clocks. Both completed the same route with 4,275 presentations at two emulated vblanks each. Neither log reported errors or mixer progress gaps over 35 ms.

| PPSSPP measurement | Matte | Suit reflection |
| --- | ---: | ---: |
| Actor phase, 95th percentile | 4,672 µs | 5,126 µs |
| Ready interval, 95th percentile | 5,846 µs | 6,181 µs |
| Peak display list | 15,564 bytes | 15,736 bytes |

These are single emulator runs per variant. They establish a reproducible workload. Console frame pacing, storage latency, sound and sustained performance still need device measurements.

## Visual regression

1. Run `make gallery-check RUN=rooms-01` to compare 170 native color views with and without cell rejection. Run `make gallery-coverage-check RUN=ids-01` separately to compare surface labels. Inspect decals, door edges and thin geometry. The label pass isolates world coverage and omits actors and effects.
2. Run `make replay-fight RUN=scene-01`, `make replay-check RUN=scene-01` and `make review RUN=scene-01` with the [local reference take](PARITY.md). Review motion, contact and framing in the clips as well as the 31 matched pairs. The seven HUD intervals use a three-tick tolerance. The drain views cover different phases of the interaction.
3. Keep recording timestamps, emulation speed, application FPS and simulation ticks distinct. Use the reference guide's 98–102% speed and 28–32 FPS checks. Inspect the selected intervals for stalls and retries before drawing timing conclusions.

## Physical PSP protocol

**Pending.** No physical PSP was available for these measurements. Build a private kit with a fresh name and verify it before copying any files.

```sh
make device-kit RUN=local-01
make device-verify RUN=local-01
```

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

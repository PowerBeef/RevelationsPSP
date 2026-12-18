# Resident Evil Revelations · 3DS to PSP engineering plan

For daily work, start with [the development workflow](DEVELOPMENT.md). This plan describes the larger production scope. The [playable controls](../README.md#play-the-opening-route) and [Episode 1 budgets](GRAPHICS_OVERHAUL.md#4-memory-and-streaming) govern the current seven-room build.

**Decision** — Build a native PSP runtime and a desktop content converter. The playable portion of Episode 1 connects seven rooms. Its two PPSSPP replays pass the measured first-encounter timing checks. Verify additional play styles, checkpoint reloading and performance on a physical PSP-1000 before expanding the scope.

**Current milestone** · The [EP16 checkpoint](#ep16-checkpoint) covers the seven-room renderer, the drain sequence and local movie playback. The remaining work includes checking moving galley views for residual flicker, collecting fresh performance traces and completing [PSP-1000 validation](IMPLEMENTATION.md#physical-psp-protocol). See the [EP04 study](GRAPHICS_OVERHAUL.md), [hardware guide](PSP_HARDWARE.md) and [local graphics audit](../build/graphics-audit/index.html) for the design tradeoffs.

**Reference** — US Rev. 00, CTR-P-ABRE, program ID `0004000000060200`. The source is the supplied 4 GiB card image, identified by [its recorded hash](inventory.json). No engine source, authoring project or original build system was present. If compatible source becomes available, first evaluate reuse of gameplay, serialization and asset exporters. Retain the PSP platform layer, budgets and acceptance tests either way.

**Working assumptions** — Target stock PSP controls, the 32 MiB model, a Memory Stick or PSP Go storage install, and 30 fps. Extra RAM on later systems can cache data. Each must play the same levels with the same encounter logic. Keep source assets and generated builds local. Before any external release, establish permission for the content, branding, codecs and distribution method.

## 1 · Scope and evidence

Use the [Capcom 3DS manual](https://static.capcom.com/manuals/rer/RER_3DS_DMNL_EN.pdf#page=6) for mode and input requirements. Use the [original edition content index](https://3ds.pzfans.com/resident-evil-revelations/) and [3DS walkthrough](https://gamefaqs.gamespot.com/3ds/997778-resident-evil-revelations/faqs/63742) to seed the test list. Resolve differences by recording the supplied revision in play. Keep a separate row for each difficulty, branch, cutscene, mission condition and unlock. Do not import content changes from later editions.

| Deliverable | Completion evidence |
| --- | --- |
| Campaign | All 12 episodes, character changes, partner behavior, alternate routes, puzzles, underwater sequences, timed events, bosses, difficulty modes, results, ranks, replays, extras and credits. Complete a fresh profile and a second run from cleared data. |
| Raid | All 20 regular stages across their available tiers and the Ghost Ship bonus stage. Verify solo and two-player paths, lobby, loadouts, shop, progression, missions, drops, failure, rewards and unlocks against the 3DS version. |
| Front end and presentation | Title, settings, all original text and voice choices, maps, inventory, scan feedback, readable documents, tutorials, galleries and accessibility settings. Check every screen on real LCDs. |
| Platform services | Local co-op on wireless models, a separately tested remote co-op replacement, portable mission exchange and offline progression. Track what each model can offer. A solo-only build is incomplete. |
| Persistence | New game, checkpoints, settings, independent slots, Raid profile, suspend/resume, interrupted saves, upgrades and bad-media recovery. A damaged write must leave a previous playable state. |

### Playable route · Episode 1

The [interactive build](../build/Episode1/EBOOT.PBP) connects the boarding deck, cargo hold, first passage, storeroom, lower passage, dining room and galley. The first fight follows the drain interaction described in the [3DS walkthrough](https://www.cheatcodes.com/guide/faq-and-guide-resident-evil-revelations-3ds-96247/). See the [controls](../README.md) and [Azahar capture workflow](PARITY.md).

- [Conversion](../tools/episode.py) preserves stage coordinates at 0.01 scale. EP16 includes seven scenes, three actors, handheld props, hinged doors, a rigged chain, fans, a drain cover, room light data and a glyph atlas. Render positions use local origins to stabilize overlapping surfaces. Collision and saves stay in stage space. [The pack](IMPLEMENTATION.md#pack-and-memory) occupies 22,257,216 bytes on storage, with 5,738,688 resident bytes and an 8,412,416-byte page arena. The PSP reads the archive from the EBOOT. These sizes exclude code, work buffers, thread stacks and overhead.
- [Collision](../runtime/episode/game.h) tests the floor and a 0.275 unit player radius. In the last four rooms, the converter augments scr_w with standing surfaces from rendered meshes. Two-metre spatial buckets reduce candidate counts. The long north corridor connects both sides of the lower passage. Approximation remains around low props, moving geometry, stairs and corners.
- [Animation conversion](../tools/motion.py) samples LMT v67 rotation, translation and scale into per-frame joint matrices. The [runtime](../runtime/episode/animation.h) interpolates and crossfades poses before skinning with up to four weights. The selected path shares repeated positions and shading and uses the VFPU for common transforms. Jill uses pl1010, Parker uses pl1020 with shared pl1000 motion, and the Ooze uses em1000. Five paired UZf motions share a clock and collision-checked root paths. The [clip choices](../runtime/episode/motions.inc) are inferred. See also the [community LMT format study](https://github.com/DemonDrugd/MHGU-blenderImporter).
- [Combat](../runtime/episode/combat.h) uses the supplied drain and spawn positions. The Ooze commits to its approach, grab or swipe and can miss, stagger and fall. [Parker](../runtime/episode/partner.h) seeks a clear angle and checks Jill's position before each assist. Agent paths have independent caches. [Grab escape](../runtime/episode/grapple.h) has early and late opportunities. The [comparison guide](PARITY.md) separates observed timing from tuned damage, input thresholds, camera and AI decisions.
- [Audio](../runtime/episode/audio.h) mixes the converted door and [eleven combat cues and two inspection voices](../runtime/episode/sounds.inc) with generated room, movement and checkpoint effects. Independent voices let both actors, the enemy and impact sounds overlap. The inspection includes English subtitles. Most dialogue and the music system remain open.
- [Host tests](../tests/episode.c) cover both traversal directions, obstruction cases, ammo depletion, defeat, retry, evasion, interrupted assists, victory, truncated saves, skinning and audio. The [named review](PARITY.md#named-captures) pairs 35 views and checks seven local durations against a reviewed Azahar attempt. Additional attempts, physical PSP timing, cold restart and extended stability remain open.

For current local captures, run [a named review](DEVELOPMENT.md#2-establish-the-control-before-editing). The older [passage](../build/return.png), [hold](../build/cargo.png) and [galley](../build/support.png) views are historical.

### Original graphics study

Open the [viewer](../build/EBOOT.PBP) using the [build and control guide](../README.md). The two frames below come from the instrumented build in PPSSPP 2.0, PSP-1000 mode, software renderer. They verify image output at 480 × 272. They supply no physical PSP performance data.

Local viewer captures · [Perspective view of the converted deck](../build/deck.png) · [Overhead view of the same mesh](../build/plan.png)

- The [card reader](../tools/card.py) catalogued 24,429 files totalling 3,344,304,967 bytes in the application RomFS. It read 2,736 ARC v16 archives and checked the expanded sizes of all 50,312 entries, including 10,516 zlib entries. Member counts include duplicates and sit inside the file total. The [NCCH layout](https://www.3dbrew.org/wiki/NCCH) informed the reader.
- The [stage report](stages.csv) found 1,718 MOD v230 records across 167 stage archives and 50 stage directories. It counts 10,879 mesh batches with seven layout/stride combinations. File counts do not equal unique rooms or simultaneously visible geometry.
- The [converter](../tools/cook.py) handles **one of nine models** in `s100_1_scroll.arc`, the static Kanpan deck. It resolves material names with inverted CRC32, converts four vertex layouts, remaps strip indices and matches the model header's 7,639 triangles. It emits 10,105 vertices, 16 strips and 13 swizzled RGB565 base maps with three mip levels each. Texture data occupies 494,592 bytes of the 770,070-byte pack. The lighting is an approximation. Source alpha, normal maps, light maps, environment passes, moving objects and the sky remain outstanding.
- The [viewer](../runtime/main.c) draws from main RAM, uses 16-bit double buffering and depth, and waits for two vertical blanks per presentation under normal load. It has orbit, pan, inspection, overhead view and a pause overlay. It embeds the pack in the executable. It has no player, simulation, media playback, save data, network or room streaming.

## 2 · Hardware choices and limits

The original [3DS hardware](https://www.3dbrew.org/wiki/Hardware) has dual ARM11 cores, a PICA GPU, 128 MiB main memory and 6 MiB graphics memory. The [PSP architecture](https://www.copetti.org/writings/consoles/playstation-portable/) uses an Allegrex MIPS CPU up to 333 MHz, a vector unit, a fixed-function Graphics Engine, 32 MiB main RAM on the first model and 2 MiB graphics eDRAM. Processor clock rates alone cannot predict throughput. The ARM program cannot run directly on Allegrex. Budget around one gameplay CPU and use supported media services.

| Constraint | Implementation | Validation |
| --- | --- | --- |
| CPU and scheduling | Compile a portable C simulation for host tests and PSP. Fixed 30 Hz simulation, timestamped input at display cadence, interpolation for presentation. Limit catch-up to two ticks per frame. Profile before moving hot math to VFPU. | Replay the same input at 20, 30 and 60 presentation updates per second. Compare event order, timers, positions and checkpoint state. |
| Two displays to one | Project a single view. Preserve vertical field of view and expand horizontal framing to 480/272. Review camera reveals at both edges. Reflow lower-screen information into context panels. | The PSP draws 36% more pixels than one 400 × 240 eye. Budget fill rate on the target. Test camera collision, subtitle overlap, doors and surprise reveals. |
| Materials and lighting | Use [PSPSDK GU](https://pspdev.github.io/pspsdk/group__GU.html) indexed batches. Bake illumination and ambient occlusion into vertex colors or base maps, preserve authored light changes with alternate color tables. Use tightly bounded projected effects, fog and small contact shadows. | Compare matched dark corridors, emergency lighting, deck rain and water surfaces. Check silhouettes, usable item contrast, banding and coverage of translucent surfaces. |
| Input | Use [analog sampling and button edges](https://pspdev.github.io/pspsdk/group__Ctrl.html). Route input through a context table and use calibrated radial dead zones. | Test one-handed modifier transitions, worn nubs, rapid button changes and simultaneous actions without a second stick or touch. |
| Storage and services | Convert offline into seekable packs. Keep saves, audio and room reads bounded. Defer speculative reads whenever audio is low. | Log slow-card reads, seek counts, free space, queue underruns and time from door use to control return. |

### Memory ledger

The table below is a provisional whole-game allocation including future services. For Episode 1, compare the [current allocations](IMPLEMENTATION.md#pack-and-memory) with the [per-owner budgets and overlap cases](GRAPHICS_OVERHAUL.md#proposed-psp-1000-arenas). Both include the same 3 MiB margin. Do not add these two budgets together.

Treat **24 MiB as a planning ceiling** for the whole application, including code, libraries and stacks. Measure actual headroom at boot and after loading media and network modules with [PSPSDK memory queries](https://pspdev.github.io/pspsdk/group__SysMem.html). Track largest free block as well as total free space. If usable memory is lower, shrink caches and split rooms before reducing the safety margin. No expanded-memory dependency.

| Main RAM allocation | MiB |
| --- | ---: |
| Code, globals, libraries and thread stacks | 3.00 |
| Simulation, scripts, collision and navigation | 2.50 |
| Resident geometry and indices | 3.00 |
| Texture pages, palettes and light data | 4.00 |
| Actors, animations and pose buffers | 2.50 |
| Audio mixer, banks and streaming rings | 1.50 |
| Incoming room, I/O and decompression | 2.00 |
| GU lists, dynamic vertices and temporary effects | 1.00 |
| HUD, glyph cache, saves and networking | 1.50 |
| Unallocated margin | 3.00 |
| **Total** | **24.00** |

Each 512-pixel-stride × 272-line × 2-byte buffer uses 272 KiB. Two color buffers and one depth buffer use **816 KiB**, leaving **1,232 KiB** of the 2,048 KiB eDRAM. For Episode 1 trial 896 KiB for hot textures, 128 KiB for UI, 80 KiB for effects and 128 KiB spare. Count any retained source copy separately in RAM. EP16 uses 861 KiB of eDRAM for five hot texture chains. The source copies stay in main RAM. The current movie player waits for outstanding draws, keeps the room and uses a temporary decode buffer and packet ring. Profile the maximum overlap during transitions, including a checkpoint and a reconnect.

### Frame and streaming budgets

These numbers are proposed gates. Benchmark a physical PSP-1000 at the requested 333 MHz, confirm the achieved clock, and repeat on battery and AC. Keep the [display timing](https://pspdev.github.io/pspsdk/pspdisplay_8h.html) and [power APIs](https://pspdev.github.io/pspsdk/psppower_8h.html) behind the platform interface.

- Start with 33.3 ms per frame. Target at most 20 ms CPU work including 6 ms simulation/AI, 5 ms animation and skinning, 4 ms visibility/submission, 3 ms audio and I/O, and 2 ms UI/other. Target at most 25 ms GE work. Overlap the two using fenced lists and measured cache writeback. Until overlap is demonstrated, measure their combined critical path. Keep its 95th percentile under 30 ms.
- Begin profiling at 25,000 submitted nondegenerate triangles and 100 world batches per view. Record actual index counts including degenerates, material switches, translucent coverage and draw-list bytes. If GE-bound, reduce overdraw and visible sectors first. If CPU-bound, reduce distant pose sampling and pool transient work. Preserve encounter populations, collision and event timing.
- On each ten-minute stress route, require at least 99% of gameplay presentations within two display refreshes and no unplanned gap above 100 ms. Exclude only logged load screens and suspend. Require no audio underruns. Record every miss and compare with an uncapped diagnostic run.
- Measure sustained and random reads on three storage devices. Use the slowest measured throughput for scheduling. For example, 1 MiB at 2 MiB/s consumes 500 ms before seeks and decode. Start prefetch before the door trigger, exploit existing transitions, and use an explicit loading state if the next room is late. Target p95 door waits under 2 s and a cold checkpoint reload under 8 s.

## 3 · Convert the game into streamable rooms

Build on the existing reader. Use asset identity `(archive path, internal path, type ID, occurrence)` until identical payloads and dependency contexts have been proven interchangeable. MOD and MRL can share a path. Preserve original spelling, source offsets, type/version, hashes, references and conversion warnings in a desktop manifest. Assign stable integer IDs to cooked assets. Fail the content build for unresolved critical references.

1. **Prove spatial alignment.** Preserve Episode 1's shared stage origin and 0.01 scale for meshes, doors, cameras, collision and actor spawns. Confirm scale and handedness against the six candidate doorways and animated foot contacts. Classify every model in `s100_1_scroll.arc` by its runtime use. Reconcile 14,664 vertices and 11,686 header triangles in this first archive before simplification.
2. **Prioritize by incidence.** The four layouts read by Kanpan account for 8,456 of 10,879 stage batches by signature alone. Episode 1 also recognizes `82917009/24` and `f606f017/36`. Investigate `6180300a/32` for additional stages and `d6784014/28` separately for door props. A matching stride does not validate semantics. Test UV seams, signed normals, winding, restarts, animation weights and bounds on fixtures for every layout. Include the two stage models with bones. Audit character models separately.
3. **Reconstruct material intent.** Classify MRL passes by opaque, cutout, translucent, animated, emissive, light map and reflection use. Resolve diffuse references by binding plus material identity. Preserve alpha for railings and decals in 5551 or 4444. Quantize low-color surfaces to indexed textures with CLUTs. Keep 5650 for opaque gradients when appropriate. Test a higher base mip for nearby signs and faces. Validate tile order against the [3DS ETC1 layout](https://www.3dbrew.org/wiki/CGFX) and the actual TEX headers. The viewer currently discards alpha.
4. **Cull before simplifying.** Compile room bounds and door portals. Investigate the SVD visibility entries in `archive/game/stage/s100/s100_1_game.arc`. Verify with a debug view that nothing essential disappears across doorways. Batch opaque surfaces by material inside each sector, retain a depth-sorted translucent pass and use distance-based mesh reduction with hysteresis. Keep collision independent of visual detail. Benchmark `s501_1_scroll.arc` for geometry pressure (82,280 header triangles, 218 batches) and `s200_1_scroll.arc` for archive size (6,505,532 bytes). These are stress fixtures, not per-frame draw counts.
5. **Stream external packs.** Split startup, shared actors, stage sectors, movies and each voice language into files under 1 GiB. Use a versioned little-endian directory with lengths, alignment, bounds, checksum and dependencies. Align GPU data to 16 bytes and disk pages initially to 32 KiB. Compare raw reads against independently compressed pages on the slowest card. Avoid decompressing entire ARC files at runtime. Report the measured installation size after conversion. Offer selectable voice packs with all languages available.
6. **Control residency.** Keep the active sector, shared actors and required audio pinned. Prefetch likely door destinations into fixed arenas. Cancel stale requests by room generation. Open a door only when collision, encounter logic, actors and visible surfaces are ready. Retire old pages after the GE fence. Log every allocation failure and expose a recoverable retry prompt on media errors.

## 4 · Rebuild gameplay and prove behavior

The biggest unknown is how much logic lives in serialized data versus the original executable. Archive names suggest roles, but only observed behavior can confirm them. Put data interpretation, portable gameplay code and PSP services in separate modules. Use the same fixed-step core for headless desktop replays and PSP builds.

**First dependency chain.** Start at `game/episode/scene_start_list.ssl`, `map_connect_list.mcl`, `goalpoint_list.glp` and `setup.evm`. Cross-reference `archive/game/scene/ep01_1_s100.arc` with the deck's stage data. That scene archive contains ARG, LAR, ECD, XFS and LMT records, including names referring to search and door events. Trace one start, interaction, door transition, encounter, checkpoint and retry in the original. Record the intervening flags and elapsed ticks. Implement only verified meanings. Author missing behavior from reference observations in typed event tables. Report unknown actions explicitly.

| System | Production work | Gate |
| --- | --- | --- |
| World and camera | Build walkable surfaces, capsule sweeps, steps, ladders, doors, moving platforms, water volumes and camera obstruction tests. Derive navigation from validated collision. | Replay a route both ways, including backtracking and an obstructed camera. No falls through seams, stuck partners or view through walls. |
| Animation | Decode skeletons, inverse bind matrices, compressed LMT tracks and events. Sample offline, reduce keys within measured error, then compare small GE bone palettes with CPU/VFPU skinning. Keep root motion and attachment timing at simulation rate. | Overlay reference poses at contact frames. Check feet, hands, camera anchors, interaction windows and transitions for every playable character. |
| Interactions and AI | Implement player states, inventory rules, scanning, partner navigation, perception, encounters, damage, recovery and bosses. Preserve scripted triggers independently of rendering and streaming. | Compare state transitions, health, item counts, positions and event order against reference logs for each difficulty. Include failure, interruption and repeat visits. |
| Scripts and progression | Compile triggers into typed conditions and actions. Store stable object IDs, world deltas, timers, random seeds and script position. Make skips apply end-state changes once. | Skip and watch each event, then compare checkpoints. Test save/load on both sides of every chapter transition. |
| Raid | Start from `scene_start_list_coop.ssl`, `archive/game/scene_coop` and `game/coop_table`. Keep rewards and campaign progress separate, with explicit unlock links. | Complete a stage, fail it, repeat it and disconnect near results. Compare balances, mission state and unlocks after reload. |

### One-screen interface and single-stick controls

The [3DS manual's screen layout](https://static.capcom.com/manuals/rer/RER_3DS_DMNL_EN.pdf#page=7) puts the minimap, inventory, Genesis and shortcuts on the touch display. The playable build currently uses **R to run, Triangle for focus, Square for the primary action and automatic reload**. Follow the [current bindings](../README.md#play-the-opening-route) for play and regression. The table below is a future mapping experiment for the wider game. Its R, Triangle, D-pad and reload assignments conflict with live controls. Keep them in a separate input profile until validated. Verify every action without requiring the left thumb to use the D-pad and nub simultaneously.

| Context | Proposed PSP input and feedback |
| --- | --- |
| Exploration | Nub forward/back and turn. Hold L for strafe, tap L to recenter if the nub stayed neutral. Cross interacts, Circle cancels or performs the contextual turn. Preserve directional evade timing from the [3DS game system](https://static.capcom.com/manuals/rer/RER_3DS_DMNL_EN.pdf#page=8). |
| Focus or Genesis | R enters focus, nub steers, Square performs the primary action. L plus focus switches the nub to movement with heading retained. D-pad Up selects or stows Genesis. Show scan target, range feedback and progress near the reticle. Offer toggle focus and inversion. |
| Quick actions | D-pad left/right changes equipped slot, Down uses healing, Triangle selects the secondary action and Cross in focus handles reload. Hold Triangle for the secondary selection ring, release to confirm a selection. Cancel on context change. Test actions against the full source command list before freezing bindings. |
| Map and inventory | Keep a small objective/minimap overlay during exploration. Select opens the full map with L/R tabs for inventory and files. Nub pans, D-pad moves focus, Cross accepts and Circle backs out. Start pauses solo play. Online overlays leave the simulation running. |
| Touch puzzles | Replace tap targets with focus navigation. Hold Cross to grab a node, move with nub or D-pad, release to snap, Circle cancels. Preserve cable crossings, valid positions and puzzle rules. Use timed holds for the fingerprint panel and repeated or held input for rotation. Test every [touch sequence](https://www.wired.com/2011/06/resident-evil-revelations/). |

Use a 12-pixel safe inset, a legible 14–16 pixel body font as a starting point, optional larger subtitles, two subtitle lines and a high-contrast backdrop. Rebuild text from the 733 GMD files. Map text suffixes `eng/fre/ger/ita/jpn/spa` to voice folders `ENG/FRA/GER/ITA/JPN/ESP` without forcing matching languages. Run glyph, wrapping, button-prompt and truncation checks in all six languages. Test eyes-on-screen usability on both the original and later LCDs.

## 5 · Sound, cinematics and continuity

The [inventory](inventory.json) attributes 1,545,156,540 bytes to 12,947 loose MCA files and 566,497,249 bytes to 80 MOFLEX files. Together they account for **63.1%** of application file bytes. Prioritize this work before promising an install size.

**Measured on the host.** [The full movie audit](movies.json) decoded 297,032 frames with FFmpeg 9.1 and no reported errors. All 80 inputs reported a single 400 × 240 MobiClip video stream at 60/1. Seekable input matters. A pipe stopped midway through `32_090_0`, while file input produced 10,694 frames. By filename, 79 movies have six localized event tracks each. `72_090_0` has a COMMON track. MCA durations are estimates from headers. The audit did not decode that audio or verify synchronization.

**EP16 playback.** [The local movie pipeline](IMPLEMENTATION.md#inspection-and-optional-movies) converts three English route movies and three stress cases to streamed JPEG and stereo PCM. The route files total 82,924,605 bytes. [Azahar comparisons](PARITY.md#drain-inspection-and-movies) support the selected eye and two-tick picture offset for the galley and aftermath excerpts. The other 74 movies, alternate tracks, full-duration drift and device performance remain open. Retain this implementation as a control for more compact formats.

1. Decode MCA offline and validate actual sample count, loop points, channel order, cue IDs and language selection against the original. Preserve authored loops through sample-rate conversion. Mix to [44.1 kHz stereo](https://pspdev.github.io/pspsdk/group__Audio.html) with a dedicated refill thread. Start with 16 software voices and priority for speech and critical cues. Test headphones, mono fold-down and speaker output.
2. Inspect adjacent movie frames for alternating eyes, duplicates and true temporal motion. Choose a consistent eye for stereo, then convert to the correct cadence. Do not blindly drop every other frame. Fit 400 × 240 into approximately 454 × 272 with side margins, keeping subtitles separate. Preserve fades, end holds and camera cuts.
3. Trial a PSP-compatible AVC stream using the [SDK MPEG interface](https://pspdev.github.io/pspsdk/pspmpeg_8h.html). Prove container compatibility, decoder memory, sustained throughput, seek, skip and resume on physical hardware. If that path fails, benchmark lower-resolution intra-frame video with a bounded decode queue. Resolve quality and storage cost before batch conversion.
4. Drive video and subtitle timestamps from audio samples, including per-language start offsets. For example, `c1_010_0` reports 47.633 seconds of video against 53.648 seconds of Italian event audio. Check the script for a pre-roll or tail. Never trim solely to the shorter duration. Compare cue timing with the original at start, middle and end. Require drift within one 30 Hz tick after authored offsets.
5. Exercise all 80 movies with each applicable voice choice. Verify decoding under I/O pressure, skip during a fade, pause, suspend, and correct next-scene state. Test real-time LCM camera sequences separately from video.

## 6 · Saves, co-op and platform-specific replacements

**Save integrity.** Serialize an explicit schema with version, content revision, generation, length and checksum. Never dump memory addresses. Maintain two independent generations. Write and read back the inactive slot before considering it newest. On boot choose the newest valid generation and retain the previous one until another successful write. Leave both untouched on a schema mismatch. Persist pending Raid rewards with a unique transaction ID to prevent double grants. On suspend stop accepting new I/O, quiesce the mixer and record safe replay positions. Reopen storage and restore clocks, controller state, graphics and audio after resume. Test low space, removal, power interruption and old saves. Do not assume compatibility with 3DS save files.

**Two-player Raid.** [Capcom describes local and online play](https://static.capcom.com/manuals/rer/RER_3DS_DMNL_EN.pdf#page=12). Use one host-authoritative session model. Start with [PSP ad hoc transport](https://pspdev.github.io/pspsdk/pspnet__adhoc_8h.html), then evaluate an independently operated relay for remote sessions. Sequence inputs by tick, interpolate snapshots, acknowledge critical events, compare room state at checkpoints, and commit rewards exactly once. Require a content-version match. Run a two-device prototype early to measure WLAN memory before fixing the room budget. Include host exit, radio disabled, suspend and asymmetric slow loads. Repeat local and remote tests with 100 ms round-trip latency and 2% packet loss in the test harness.

**Platform differences.** [Nintendo ended the original 3DS online service in 2024](https://en-americas-support.nintendo.com/app/answers/detail/a_id/63227). The proposed remote service requires separate hosting, support and compatibility testing. Mark online parity open until it works end to end. Replace background StreetPass with opt-in mission exchange during a lobby encounter and an offline mission generator preserving progression. Keep these changes visible in release notes. [Sony confirms the PSP-E1000 lacks Wi-Fi](https://blog.playstation.com/archive/2011/08/16/new-psp-announced-at-gamescom-2011/comment-page-2/). Hide unavailable network controls there and verify every offline unlock remains attainable.

## 7 · Delivery sequence and decisions

**Current status.** Phase 0 has a local inventory, decoded movie census and working scene. Phase 1 has an instrumented Azahar take. The prototype exercises parts of phases 2 and 3, including six two-way transitions, checkpointing, partner AI, defeat, retry and victory. The EBOOT contains a pinned section and a paged room archive. Three optional movie files accompany the interactive build. Streamed travel, save recovery and sustained play have emulator coverage. Physical controls, storage behavior, cold reload, suspend and hardware performance still need a console. Track progress against each exit condition independently.

### EP16 checkpoint

**EP16 Playtest 02.** Development is paused after the first galley encounter. The latest complete gameplay review is `ep16-playtest02-suit-resume`. It covered 35 reference pairs and passed all seven qualified HUD timing checks. The largest absolute delta was 65 ms. Image coverage measures which events were captured. Camera framing, lighting and hand placement still differ from the reference.

| Overhaul step | Evidence at this checkpoint | Remaining check |
| --- | --- | --- |
| 1. Profiling | Telemetry, trace analysis and two verified private test kits are ready. | Collect new EP16 route, soak and material measurements. The earlier EP15 timings remain historical. |
| 2. Props | The chained hatch uses three prop draws. The new drain cover, two voices, subtitles and fade have separate review frames. | Inspect the hinge and grate on the LCD. |
| 3. Simulation | The 30 Hz clock passed the stall tests. The rendering fix preserved the route events and combat trace. | Measure live pad latency and interrupted play on hardware. |
| 4. Streaming | The host exercised 120 transitions. PPSSPP rejected an incomplete archive, a bad first room and a failed crossing without advancing the save. | Test slow storage and rapid reversals on a PSP. |
| 5. Geometry and visibility | The lower passage seam and galley aim fixes passed 229 color views and 229 surface views against full geometry on each of two PPSSPP renderers. | Separate camera motion from residual surface flicker in the completed sweeps. |
| 6. Lighting and materials | Room lighting, shadows and material passes are active. [The aim test](IMPLEMENTATION.md#galley-aim) measured 308 surface reversals over 51 frames in software, down from 72,280. | The [cold-start suit check](IMPLEMENTATION.md#suit-color-after-a-cold-start) passed. Compare sustained suit and matte costs and inspect dark scenes on the LCD. |
| 7. Characters and camera | The encounter replay covered defeat, retry, three escapes and victory. The vector check compared 1,426,083 positions with the scalar path. | Recheck off-route contact, occlusion and real controls. |
| 8. Physical validation | **Pending.** No PSP was available. | Follow the [device protocol](IMPLEMENTATION.md#physical-psp-protocol) and report console measurements separately. |

**Movies and demos.** The private EBOOT and ISO were verified under `EP16-Playtest-02`. The completed Vulkan run `ep16-playtest02-full-vulkan` covered all six streams, failure cases and cold reload. The short `ep16-playtest02-suit-story` run verified the later suit build. Both reported zero dropped frames and zero starvations. The earlier interrupted movie run is historical. The [reference check](PARITY.md#drain-inspection-and-movies) supports a two-tick picture delay for the galley and ending excerpts.

### Resume EP16

1. Follow the [fresh-clone checklist](DEVELOPMENT.md#resume-from-a-fresh-clone). If the private backup is available, use `build/reviews/ep16-playtest02-suit-resume-20261213T033800694986Z` as the next `BASELINE`. The shorter run named `ep16-playtest02-suit` was interrupted.
2. **Restart profiling with a new run name.** The interrupted `ep16-playtest02-timed` trace lacks a final report. Keep it for diagnosis. After configuring PSPDEV and PPSSPP, run the following separately from captures, one at a time. Check the names are unused.

```sh
make profile-run RUN=ep16-playtest02-timed-r2
make material-study RUN=ep16-playtest02-coat-r2
make soak-run RUN=ep16-playtest02-steady-r2
```

3. Reuse the [completed galley sweeps](IMPLEMENTATION.md#galley-aim) before recording more. Examine angled cases 7 and 13, then moving cases 14–17. Compare the note and backsplash after compensating for camera movement. The ordinary gallery check covers only the original aim trajectory.
4. Test live controls, reverse travel, off-route contact and a previous checkpoint. Preserve the distinction between emulator results and [physical validation](IMPLEMENTATION.md#physical-psp-protocol).

### Production phases

The estimates below are planning ranges for a small experienced team with dedicated engineering and QA time. They assume access to the supplied image and reference play, with no engine source. Treat the first playable section as a funding decision. The hardest uncertainty is the effort to reproduce event and actor behavior. A full production date needs measured throughput.

| Phase | Owner and indicative time | Exit condition |
| --- | --- | --- |
| 0 · Evidence | Tools and graphics | Inventory, stage census, movie decode and one static scene in PPSSPP complete. Physical baseline pending. |
| 1 · Hardware and reference | Platform engineer and QA, 1–2 weeks | Log real CPU/GE time, memory, I/O and button latency. Capture a reference path from Episode 1 and document event timing, UI and save state. |
| 2 · One connected location | Tools, graphics and gameplay engineers, 4–8 weeks | Two connected sectors with aligned collision, camera, animated actor, streaming, contextual prompts and one door transition on PSP-1000. In parallel, prove one localized movie and a two-device networking test. |
| 3 · Playable section | Gameplay, animation, UI, audio and QA, 8–16 additional weeks | Boot from title, play the opening route through an encounter and checkpoint, retry, save, cold-load and resume. Include partner behavior, audio, a scanner interaction where authored, and an early touch puzzle as a separate fixture if necessary. Meet memory and pacing gates. |
| 4 · Production forecast | Technical lead and producer, 2–4 weeks | Repeat conversion on a dense late room, a water sequence, a boss and a Raid stage. Document manual fixes, unknown script types, compatibility gaps and person-days per content type. Approve scope, staffing and dates only after this sample. |
| 5 · Content production | Parallel campaign, Raid, platform and localization work | Batch rooms by shared dependencies. Require each episode and Raid tier to pass reference comparisons, all languages, checkpoints and performance before closing it. Resolve online support and mission replacement before feature lock. |
| 6 · Release candidate | QA, engineering and release lead | Pass the matrix below with zero release blockers. Rebuild from the pinned input and toolchain, compare output manifests, rehearse upgrade and rollback, then archive evidence. |

**Forecast method.** Separate fixed engine work from per-room, per-actor, per-event and per-language costs. Count remaining unique tasks using the manifest and reference logs. Multiply each class by observed median and upper-quartile person-days from phases 3–4. Add regression, integration and platform work separately. Convert effort to elapsed time using available staff and dependencies. Reforecast after each episode. A failure to recover script semantics, sustain audio while streaming or fit the first model's RAM triggers a design review before mass conversion.

### Next implementation tickets

1. Repeat the [EP16 device protocol](IMPLEMENTATION.md#physical-psp-protocol) using a PSP-1000 and representative sticks. Compare the same scripted state sequence with live play. Review the doorway, long passage and galley on the LCD. Use the trace to prioritize bottlenecks before adding content.
2. Use the six local tests, including `32_090_0`, `72_090_0` and `c1_010_0`, to measure decode time, memory during playback, skip and return on the console. Validate additional language schedules against the original and extend to the remaining clips.
3. Verify cold reload and interrupted saves on hardware. Demonstrate one two-player room with reward reconciliation before scaling to all Raid stages.

### Release matrix

| Test set | Required outcome |
| --- | --- |
| Automated build | Use `make check` for a source checkout. Locally run `make host-check`, `make replay-fight` with a fresh name and `make review` against the approved control. Re-run `make audit` and `make movies` for content pipeline changes. Reserve `make` and `make smoke` for viewer regression. Keep game data and generated reports off hosted runners. |
| Real hardware | PSP-1000 is the minimum. Test PSP-2000/3000, Go storage and E1000 offline. Use PPSSPP software and accelerated rendering for regression. Require physical evidence for timing, controls, audio, networking and power behavior. |
| Functional parity | Record expected and actual outcomes for every episode, Raid stage/tier, puzzle, encounter variant, mission and unlock. Verify fresh game, cleared profile, all difficulty modes and all supported language combinations. |
| Stability | Four-hour mixed-mode soak on the minimum model, 100 door round trips, 50 suspend/resume cycles, repeated save interruption, two-device reconnect and storage removal. No unbounded memory growth, unrecoverable progress loss, duplicated rewards, crashes or softlocks. |
| Visual and audio acceptance | Compare matched camera poses and cue sheets on hardware. Reject missing critical feedback, unreadable text, clipped interaction prompts, dialogue dropouts and distracting frame pacing. Obtain human review of every intentional adaptation. |
| Release record | Record input hash, build identifier, pack hashes, sizes, platform results, open deviations, service availability and recovery instructions. Every required feature has an owner, evidence and a pass or explicitly agreed exception. |

Use the [saved encounter](PARITY.md) for the first comparisons. Record additional controlled interactions where the current take cannot identify a rule, including missing the lock and revisiting the cleared hatch.

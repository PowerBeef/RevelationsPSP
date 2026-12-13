# Episode 1 graphics and engine overhaul

**EP04 baseline and design record · 12 December 2026**

The [EP16 implementation report](IMPLEMENTATION.md) supersedes the present-tense descriptions, file layout, reproduction commands and proposed work below. Use it for today's measurements, remaining limitations and physical tests. The original hypotheses and budgets stay here so the improvements can be checked against the same starting point.

Make the chained deck hatch the first acceptance scene. It can demonstrate correct assets, lighting, depth, contact, transitions and save behavior in one place. Then tackle the lower passage for geometry stability and the galley for character quality. Keep the PSP-1000, 480 × 272 output, 30 Hz gameplay and existing saves throughout.

[Hardware research and SDK sources](PSP_HARDWARE.md) · [Interactive evidence](../build/graphics-audit/index.html) · [Audit data](../build/graphics-audit/audit.json) · [Historical comparison](../build/parity/index.html) · [Full production scope](PORT_PLAN.md)

The study below uses the **EP04** build that preceded the overhaul. The user-supplied US card, decoded art, recordings and binaries stay local. Running `make graphics-audit` uses the checked-out code and local inputs. Reproducing EP04 requires its source and pack. Use [the development workflow](DEVELOPMENT.md) for a named PPSSPP run, a new comparison and a reproducible before/after snapshot.

| Local Azahar capture, top screen | Local PSP replay, matched crop |
| --- | --- |
| [Warm stencilled hatch, linked chains and the interaction prompt](../build/parity/lock-Azahar.png) | [Flat panel, stepped diagonals and the lock prompt](../build/parity/lock-PSP.png) |

## Decisions first

| Priority | Evidence from this build | Decision and proof of improvement |
| --- | --- | --- |
| 1 · Restore missing surfaces | At the lock prompt, 89 of 134 draw calls are untextured rectangles forming the hatch. The original door and chain base maps are present. | Import the authored objects, preserve the lock state and verify both sides. Target ≤8 draws for a visible locked hatch and zero when fully culled. Check paint, readable markings, linked contours and response to movement. |
| 2 · Protect play under load | Simulation advances once per rendered loop. A slow draw or save can stretch game time. The largest replay pose leaves 30 of 10,240 dynamic vertex slots unused. | Separate clocks, instrument waits, enforce buffer budgets and keep the live game and replay on one command path. Decision gates apply with sound, saves, AI and overlays running. |
| 3 · Stop surface loss and wasted work | The lower passage submits up to 48,966 world triangles. A uniform coarser mesh raises possible projection losses. | Test precise visibility, contiguous index runs and selective protection near the camera. Compare against a conservatively clipped, all-visible control. Preserve collision geometry. |
| 4 · Restore depth and material identity | 44 of 156 selected world groups bind a named light map. The current world path uses base textures with approximate vertex light. | Prove UV2 and light semantics. Restore pools of light, wet edges, grounding and cutouts with offline baking and selective passes. Preserve contrast on the LCD. |
| 5 · Spend measured headroom | Textures occupy 57.42% of the pack. Selecting every original top mip exceeds the current whole-app budget. | Stream rooms, prioritize close assets and measure residency. Profile 565 dithering against 8888, CPU against GE skinning, and bounded effects individually. Promote only improvements visible in motion. |

The PICA200 can combine multiple textures and evaluate fragment lighting. The PSP GE has a single texture stage and fixed vertex lighting. Preserve the **appearance** with offline computation plus a few localized moving effects. Capcom's [technical interview](https://game.watch.impress.co.jp/docs/series/3dcg/393420.html) describes light maps and vertex occlusion. The [GDC coverage](https://game.watch.impress.co.jp/docs/news/517748.html) describes selecting lights by area. The [hardware guide](PSP_HARDWARE.md) maps these differences to public SDK calls and experiments.

## 1. Baseline and evidence quality

### Reproduce the study

```sh
make host-check
```

`make host-check` includes the graphics audit and the host tests. A standalone audit can reuse the legacy PPSSPP record for an optional state check. For a strict control, run `make replay-fight RUN=graphics-control` followed by `make review RUN=graphics-control`. The resulting `review.json` records pack bytes, p95 and peak world submissions, peak skin and highlight allocation, and total draw calls at the first lock prompt. A later review with `BASELINE` set to that directory reports workload changes. These are host counts. A finished report still needs visual and hardware assessment.

The audit needs Python 3.10+, a C11 host compiler and the same supplied image as the Episode 1 build. FFmpeg adds the decoded prop previews. Saved PPSSPP events and prepared parity frames add independent cross-checks and side-by-side review. It does not launch either emulator, replace the EBOOT, touch saves or overwrite reference footage. [Build and capture procedure](PARITY.md)

- [Pack and asset inspection](../tools/graphics_audit.py) enumerates unique aligned spans, shared maps, room dependencies, MRL commands and candidate prop bindings. The shader roles of non-base channels remain hypotheses. Knowledge of the current file layout is version-specific.
- [Host probe](../tools/graphics_probe.c) uses the real simulation, camera, pose, draw and HUD code with GU calls counted on the host. It mirrors the full smoke inputs, assumes successful saves and records [per-frame work](../build/graphics-audit/trace.csv) and [camera transforms](../build/graphics-audit/views.csv). The 4,275-frame run agrees with the [saved PSP replay](../build/memstick/route.txt) on length and peak world triangles. Room, HP and ammunition agree at all 31 [logged events](../build/memstick/events.csv). This cross-check cannot establish pose or pixel identity.
- [Projection test](../tools/graphics_guard.c) estimates XY range violations after near clipping. Its screen overlap test ignores depth occlusion, current batch culling and GE rounding. The results prioritize repro cases. They do not count actual holes.
- The [focused replay](../build/encounter/verification.json) had 1,619 two-vblank presentations out of 1,620 in PPSSPP, with four vblanks at frame 1,608 near victory. Measure save, logging, draw and wait before blaming any one. The full-route event clock is `(frame − 5) / 30`. The focused replay uses a different origin. Neither establishes physical PSP speed.
- The [timing report](../build/parity/report.json) passes all seven HUD-derived intervals. The largest absolute difference was 65 ms during the third prompt. Two lower-confidence visual estimates deserve another look. The opening shot to final recoil is about 117 ms shorter on PSP, while recoil to landing is about 130 ms longer. Review the collapse animation and landmark placement before changing the combat clock.

**Provenance.** Card SHA-256 begins `8c5770c06d37`. The exact digest is in [inventory](inventory.json). Pack SHA-256 is `cb56def9ee1742add3923da2acea4db3da1bcfa33fc803494338fc354043c114`. The audited interactive EBOOT is 18,013,130 bytes, SHA-256 `602866b9fb8f46f911ec3985990371df3fd28f5967fd8c80d3f65b1e61ad345f`. PSP GCC 15.2.0 and local `libpspgu.a` SHA-256 `5691954f85e905928f16428b27e384c86ced626f72227415e670272cb5b1b732` identify the toolchain sample. Recheck the SDK wrapper behavior after toolchain changes.

### Work per frame

Nearest-rank percentiles cover all output frames including the map, transitions and intro idle. Each column is independent. Maxima need not coincide.

| Quantity | Median | p95 | Peak | Interpretation |
| --- | ---: | ---: | ---: | --- |
| Explicit draws | 124 | 195 | 218 | Includes HUD, panels and actor highlights. Excludes internal clear and other commands. |
| World draws | 86 | 141 | 180 | Static room geometry. 472 frames exceed the 100-draw investigation threshold. |
| World triangles | 15,341 | 42,842 | 48,966 | 545 frames exceed 25,000. Peak first occurs at frame 1,751. |
| Actor strip indices | 15,230 | 23,034 | 23,512 | Includes degenerates and duplicate specular draws. |
| Texture image calls | 81 | 101 | 116 | Mip definitions. A bind does not copy a whole texture. |
| Expected GE texture flushes | 108 | 135 | 155 | Mode + image calls under the audited SDK, checked against the linked archive's disassembly. |
| Distinct bound mip bytes | 3,784,704 | 4,776,448 | 4,776,448 | Whole levels referenced. Sampling traffic needs a separate experiment. |
| Explicit CPU writeback bytes | 209,520 | 269,880 | 281,400 | Requested ranges before cache-line alignment and dirty-line effects. |
| Dynamic skin slots | 8,300 | 9,848 | 10,210 | Capacity 10,240 including padding. Early return in [mesh](../runtime/episode/display.h) can hide remaining batches on exhaustion. |
| Wet highlight slots | 0 | 1,910 | 1,910 | Capacity 2,048. Track dropped effects explicitly. |

These are workload counts. No conversion from triangle counts to milliseconds, console FPS or GPU utilization is justified. Test the three most different cases first, then the full route and free movement.

## 2. First visible milestone · the chained hatch

The immediate cause is in [`hatches()` and `panel()`](../runtime/episode/display.h). The locked version draws eight generic panels, an orange rectangle, 76 short overlapping chain rectangles and four lock rectangles. These are submitted even when the object is behind the camera. The current [converter](../tools/episode.py) loads selected rooms, actors and accessories. It never supplies these door objects to the renderer. Increasing anisotropy in an emulator, enlarging the framebuffer or sharpening the artwork cannot add the missing surfaces.

| Decoded object map at native resolution | What to recover |
| --- | --- |
| [Local base color atlas for the ship door](../build/graphics-audit/om1000_om1000_000_BM.png) | `om1000` has an orange leaf, inset plates, dark frame, weathering and stencil markings. Test orientation on the model, where the text appears on the left in the reference. |
| [Local padlock and link atlas](../build/graphics-audit/om1600_om1600_BM.png) | `om1600` has a red lock, keyhole and link detail. Compare metal response to the [additional map](../build/graphics-audit/om1600_om1600_MM.png). Its function needs verification. |

### Source trail and alignment

1. In `archive/game/scene/ep01_1_s100.arc`, the `ep01_1_s100_set_00_event` member pairs `uShipDoor01` with `om1000` at byte 5,874 and `uOMChainLock` with `om1600` at byte 9,852. Resolve full `model/chara/om/<id>/<id>.mod` and matching MRL. Treat offsets as fixtures for this card revision, never a runtime parser.
2. The first position in `ep01_1_s100_om02` at byte 28 scales to (5.566, 0.2944, 168.21717) m. The following triplet suggests yaw π. A 1.3039 m leaf extending from the hinge gives x ≈ 4.914. The chain candidate in `_om01` at byte 1,938 is (4.91557, 0.3, 168.50918) m. Their x coordinates agree to about 2 mm. **Maintain the depth offset until verified.** Confirm handedness, pivot, model space, bind pose and opening direction with multiple views.
3. The `om1000_scr00` shell has 24 vertices and 12 triangles over a 1.30 × 2.30 m slab. Treat it as a collision candidate. Compare closed fit to the jamb, door side, camera boom and character radius from both directions. `uOMValveHandle` at byte 1,752 of `_om02` suggests `om1614` but lacks the matching event pair. Keep it unplaced until verified.
4. Address assets by container, normalized full internal path, type and occurrence. Keep source spelling, material key, source digest and conversion settings. Resolve explicit MRL paths before deduplicating identical payloads. The two files named `om1600_BM.tex` under `om1600` and `om1637` have different formats (11 and 12) and hashes (`7d97b1264d…` and `97ad354f48…`). The correct binding selects the former. Preserve the gameplay motion bank `motion/chara/om/om1600/om1600.lmt` separately from the EP32 demo bank. The different slot counts cannot establish clip purpose.
5. Add a prop-specific decoder for `d6784014/28` MOD v230. The tested candidate uses origin at byte 80, scale at `128 + 88 × boneCount`, local float3 at +0, likely packed normal at +12, float UV at +16 and two joint bytes plus weights at +24. Verify scale, winding, UV V convention and neutral pose on asymmetric details. Check finite values, header bounds, index limits, weight sums and all MRL bindings. The actor path removes a root. Applying that rule here rejects all 787 door vertices and 194 chain vertices. Preserve the full prop joint namespace.
6. Expect 644 leaf triangles and two chain strips containing 926 and 120 nondegenerate triangles. There are 1,122 chain vertices, 13 joints and 31 vertices with a secondary weight. Start with a rigid leaf and a verified closed chain pose in its own stream. Test moving links with CPU transforms or local palettes after validating the LMT and pivots. A rigid transform updates the hinge without reskinning the whole leaf. Do not allocate this work out of the final 30 actor slots.
7. Initial estimate for 256² and 256 × 128 direct 16-bit maps through mip 2 is **252 KiB**. A 24-byte vertex and 16-bit triangle-list representation adds 51,924 bytes. This excludes joints, mask pages, clip data, alignment and metadata. Reserve 384 KiB in the relevant room arenas as an initial working allowance and report the actual delta. A/B a small masked metal highlight using the same depth and transformed link positions. Retire the panels for resolved objects.

The same procedure works across seven door records. Transform the local shell center by each candidate yaw and translation. Distances below compare the result with the **midpoint of the two existing directional triggers**. They test consistency with current gameplay geometry. Final placement still requires the original views.

| Connection | ARG position byte | Model | Center X, Z in metres | Offset from gameplay center |
| --- | ---: | --- | --- | ---: |
| Deck ↔ cargo | 28 | om1000 | 4.916, 168.217 | 4.0 cm |
| Cargo ↔ first passage | 273 | om1004 | −5.183, 157.508 | 4.8 cm |
| First passage ↔ storeroom | 518 | om1003 | −16.961, 140.797 | 4.7 cm |
| Storeroom ↔ lower passage | 763 | om1003 | −16.233, 130.365 | 2.1 cm |
| Lower passage ↔ dining | 1,014 | om1006 | −4.249, 122.034 | 9.9 cm |
| Dining ↔ galley | 1,259 | om1007 | −3.123, 130.748 | 3.4 cm |
| Unassigned | 1,504 | om1003 | 4.115, 139.236 | 11.12 m to nearest pair |

Use one persistent portal ID per pair with two directional triggers. The lower-to-dining leaf uses `43fb3015/32`. The other five use `d6784014/28`. Verify formats individually. Reject ambiguous auto-pairing and keep the final unmatched record out of the route logic.

### Behavior contract and tests

- **Current PSP baseline.** [`near_door` and `advance`](../runtime/episode/game.h) test a 1.6 m radius and a forward dot product above 0.05. The supplied replay first shows the prompt at frame 464. At 471 Square spends one round and sets unlocked. Cross at 472 starts a 24-step fade. At 484 the midpoint places the player in the next room, keeps nine rounds and requests a save. Preserve that branch through the graphics change.
- **Observed original.** [036](../build/take/native/036.png) shows the prompt at ten rounds, [037](../build/take/native/037.png) a closer view, [038](../build/take/native/038.png) the chain still attached at nine, [046](../build/take/native/046.png) attached at eight, [048](../build/take/native/048.png) links low on screen at six and [050](../build/take/native/050.png) the cleared leaf. The recording establishes that rounds can be spent without clearing the chain. It does not establish a four-hit requirement. Obtain a controlled hit, a miss and a repeat visit before changing interaction rules.
- **State authority.** Simulation owns locked → released → ready → opening → destination ready → transition complete. Retain the existing immediate unlock and next-step interaction by default. A short visual action may overlap the transition. Queue a valid interaction if the release animation lasts longer. Fire the effect, sound, inventory change and save at most once. Use the same state for prompts, collision, partner navigation, line of sight, camera obstruction, portal visibility and persistence. Late I/O must hold a safe closed or faded state.
- **Acceptance.** Compare approach, still, focus, unlock, falling links, open, reverse and reload from both sides. Review the lock and all chain runs, including the lower run, through ±30° yaw and camera push-in. Require no floating hinges, reversed lettering, depth flicker, detached links, slab penetration or visible void. A single valid miss must never advance a future aimed branch. Check the last-round case, holding versus pressing, map, pause, retry, interruption, a failed read and v1/v2 saves. Do not add a new persistent field unless its gameplay meaning is proven.

## 3. Keep the game stable when rendering is expensive

The [live loop](../runtime/episode/main.c) peeks one current pad sample, builds edges, advances once, may synchronously read and write save slots, draws, waits for the GE and then waits for at least two vblanks. [Pose evaluation](../runtime/episode/animation.h) currently clears a transition on a skipped tick. A single slow frame can therefore affect input or animation. Preserve the existing deterministic 30 Hz gameplay while making presentation independent.

1. **Record a control run.** Add a platform clock, tick index, presentation ID, input sample sequence and command log. Serialize explicit fields for state comparison. Include room, portal state, position and yaw, animation IDs and phase, partner target and assist, enemy stage and timers, contact events, HP, ammo, save generation and root paths. Avoid padding and pointers in hashes. Require exact discrete state and event order. Use declared tolerances for cross-CPU floats, initially 1 mm position and 0.1° yaw.
2. **Collect input separately.** Drain timestamped pad samples at display cadence, including releases between presents. Supply held state and ordered press edges exactly once to the proper tick. Today interactive Cross is already an edge, while [the grapple](../runtime/episode/grapple.h) also compares `tap_down` and the failed replay deliberately supplies a hold. Unify the command contract. Never turn one hold into repeated presses or double-filter consecutive real presses. Define consumption on pause, map, death, retry and resume. Exercise real controls as well as recorded CTM patterns.
3. **Use a fixed clock.** Accumulate elapsed microseconds × 30 with a 1,000,000 threshold to avoid integer rounding drift. Execute up to two ticks per presentation. Keep residual time, skip optional renders to recover, and report overload if debt persists. Stop accumulating game time only for explicit pause, chart, declared loading or suspend. Continue servicing controls and audio. Reset the time anchor on resume. Maintain separate presentation/UI time for responsive menus.
4. **Separate poses and output.** Update motion state, crossfade start, contacts, paired root motion and sound events per tick even when a draw is skipped. Draw an immutable snapshot. Interpolate ordinary movement only if measured latency permits. Pin QTE, hit, foot plant and interaction cues to their actual tick. Pose evaluation twice for one tick must produce identical output. No animation LOD may alter AI, visibility for gameplay, contact, hearing, collision or damage.
5. **Contain stalls.** Send immutable checkpoint snapshots to a single I/O owner. Keep [the alternating, verified save protocol](../runtime/episode/save.h), v1's open-door default, v2 inventory, battle restart and separate test saves. Associate each request with a generation. Acknowledge only after a successful readback. Prevent reload of a half-written slot, coalesce only superseded safe requests, and test quit, suspend, low space and removal mid-write. Guard the audio ring and avoid blocking it on a screenshot, file flush or fence.
6. **Test cadence independence.** Replay the same timestamped stream at 20, 30 and 60 presentation updates per second and inject 50, 100 and 250 ms stalls in separate stress runs. Compare state at equal ticks, detect any duplicated effect or lost press, and log every missed presentation separately. Test retry before and after falling, one held input across the prompt, quick press/release between frames, early and late escape, time expiry, Parker obstructed, and victory during a pending save. The seven reviewed HUD intervals retain the existing ±100 ms limit. Preserve their measured errors as regression targets.

## 4. Memory and streaming

### What costs bytes today

The [build](../runtime/episode/psp.mk) embeds one pack in read-only data and disables large-memory mode. `psp-size` reports 17,956,808 bytes text, 2,820 data and 631,688 BSS, totaling **18,591,316 bytes** before heap, stacks and other runtime costs. The pack is already in the text figure. Avoid adding it twice. `PSP_HEAP_SIZE_KB(1024)` requests another MiB.

| EP04 content | Unique bytes | First action |
| --- | ---: | --- |
| Room maps | 7,848,960 | Pin the active room. Deduplicate across neighbors. Restore selected high mips. |
| Actor maps | 2,346,496 | Keep the player and visible partner. Prefetch the enemy before reveal. |
| Room vertices and indices | 4,024,680 | Use room-local packs and retain the near-camera safeguards. |
| Joint matrices and root paths | 2,772,256 | Split common and encounter clips. Validate bounded key reduction. |
| Actor bind vertices and indices | 419,852 | Separate rigid pieces and test local palettes. |
| Audio | 198,784 | Retain critical effects. Stream long audio separately. |
| Collision | 102,260 | Keep stable and independent of visual mesh simplification. |
| Directories and padding | 42,716 | Version every added field and track alignment. |
| **Total** | **17,756,004** | The [ledger](../build/graphics-audit/audit.json) accounts for every byte. |

Of 60 distinct selected world base maps, 13 have a 512-pixel dimension. Changing the global limit from 256 to 512, holding 16-bit storage and up to three levels constant, raises room maps to 13,655,040 bytes. The added **5,806,080 bytes** would push measured ELF plus requested heap **280,148 bytes over 24 MiB**, before thread stacks or new props. Fix source selection first and choose high-resolution residency by visible detail per byte.

### Proposed PSP-1000 arenas

Treat 24 MiB as a planning envelope. Measure what the process actually receives after modules. This is an Episode 1 revision of the broader [allocation sketch](PORT_PLAN.md). Every buffer has one accounting owner, including allocations inside a heap. The margin is unavailable for ordinary content.

| Main RAM owner | MiB | Peak test |
| --- | ---: | --- |
| Code, libraries, other globals, stacks and allocator overhead | 2.00 | Link map, maximum stack use and loaded modules |
| Game, scripts, collision and navigation | 1.25 | Adjacent rooms, gates, party and encounter |
| Static geometry, indices and prop meshes | 2.50 | Lower passage and dining overlap |
| Texture storage in main RAM including retained upload copies, palettes and light data | 6.50 | Adjacent room union plus visible actors and doorway |
| Rigs, bind meshes, clips, actor indices and palettes | 3.50 | All three actors, transition and release |
| Two GU frame arenas, dynamic vertices, UI vertices and clip scratch | 1.50 | Simultaneous in-flight lists and largest legal pose |
| Sound banks, mixing and rings | 1.25 | Overlap door, ambient and encounter cues |
| File requests, staging, decode scratch and telemetry | 1.50 | Slow media and cancellation |
| UI assets, save snapshots and remaining services | 1.00 | Map, save verification, overlay and callbacks |
| Unallocated margin | 3.00 | Retain at the worst peak, including room swaps |
| **Total** | **24.00** | Reduce cache sizes if measured availability is lower. |

**Transition stress.** Among adjacent pairs the biggest unique world texture union is deck + cargo at 4,257,792 bytes. Together with all actor maps and two door maps that would reach 6,862,336 bytes, already 46,592 over the 6.50 MiB allowance. Leaving the 731,136-byte enemy texture set out of those rooms restores room for the door. The largest combined geometry is lower passage + dining at 1,922,442 bytes. The galley pair and actor maps cost 6,367,744 texture bytes before new materials. Use the exact [adjacency ledger](../build/graphics-audit/audit.json) at conversion time. Count the two largest *simultaneous* sets, avoid assuming their independent maxima belong to one frame.

**Streamable successor to EP04.** Keep a known-good EP04 build. Emit a versioned little-endian manifest with stable asset IDs, original container and path, type, occurrence, content hash, dependencies, bounds, alignment, uncompressed size, decoded stride, format, mip offsets, checksums and fallback tier. Split startup, shared actors, rooms, encounters and audio. Bake platform-ready bytes on desktop. Bounds-check every offset, index, count, product and dependency before publishing a page. Keep validated collision pinned until its replacement is ready. Preserve the existing save schema unless gameplay changes require migration.

Trial 16, 32 and 64 KiB pages with raw and independently compressed blocks. For each device measure p95 seek, p05 sustained read rate, p95 decode and upload. Prefetch when predicted time to door ≤ seek + remaining bytes / conservative read rate + decode + upload + safety margin. Start with a 200 ms margin and retune from misses. Pin active pages and critical sound. Cancel obsolete requests by generation when reversing. Publish the next room atomically at the fade midpoint only after its collision, gameplay, spawns, camera and mandatory visual pages validate. Hold an explicit load screen if late. Release old pages only after all graphics, gameplay and audio readers retire. A failed page must leave a playable prior checkpoint.

### eDRAM choices

[Current setup](../runtime/platform.h) uses a 512-pixel pitch. Each 16-bit color or depth buffer consumes 512 × 272 × 2 = 278,528 bytes, or 272 KiB. The three start offsets are `0x00000`, `0x44000` and `0x88000`. Space after `0xCC000` is currently unassigned.

| Layout with one 16-bit depth surface | Surfaces | Free from 2,048 KiB | Decision |
| --- | ---: | ---: | --- |
| Two 5650 colors | 816 KiB | 1,232 KiB | Control. Try 896 KiB of hot pages, 128 KiB for UI, 80 KiB for effects and 128 KiB reserve. |
| Two 8888 colors | 1,360 KiB | 688 KiB | Compare gradients, skin, fog and visibility in black areas. Try 352 KiB of hot pages with the same remaining allocations. |
| Three 16-bit colors | 1,088 KiB | 960 KiB | Only if a trace isolates presentation blocking. Measure extra input delay. |
| Three 8888 colors | 1,904 KiB | 144 KiB | Defer. Little space for a hot working set or effects. |

Two **command arenas** do not require a third color buffer. Reserve offsets with alignment, guard regions and a checked high-water mark. An 80 KiB effects experiment fits a 256 × 128 and a 128 × 64 16-bit target. Track padded dimensions, active viewport and sampling edges. Keep unused pages available until an experiment passes. Compare GE reading directly from RAM against pinned eDRAM for high-reuse close assets. Include upload time, synchronization and lost cache space. Keep cold maps in RAM. Do not upload every bound mip on every frame.

## 5. Geometry, artifacts and visibility

### Decide where culling pays

EP04 expands 57,867 nondegenerate source strip triangles into 146,292 world triangles to bound edge length. It groups their centroids into roughly 6 m XZ cells and culls with a broad horizontal test. The host experiment keeps **exactly the same triangles**. For each source buffer it groups centroids into cells, expands a 3D box to contain every member vertex and tests six camera planes with a small tolerance. Sorting by buffer, Z and X allows consecutive visible index ranges to be drawn together when state is identical. This estimate assumes a repacked index buffer, opaque order independence and the draw-count cap.

| Room | Frames | Current p95 world triangles / draws | 3 m p95 triangles | 3 m p95 visible cells / contiguous runs |
| --- | ---: | ---: | ---: | ---: |
| Boarding deck | 483 | 16,203 / 97 | 11,857 | 155 / 42 |
| Cargo | 196 | 16,561 / 121 | 12,364 | 182 / 51 |
| First passage | 277 | 10,601 / 85 | 8,831 | 101 / 16 |
| Storeroom | 231 | 6,613 / 63 | 5,190 | 68 / 24 |
| Lower passage | 802 | 48,641 / 173 | 44,967 | 370 / 73 |
| Dining | 488 | 24,683 / 72 | 16,403 | 137 / 40 |
| Galley | 1,798 | 15,426 / 90 | 7,881 | 107 / 40 |
| **Entire replay** | **4,275** | **42,842 / 141** | **33,072** | **231 / 49** |

With the same 3D test, 6 m cells give 37,183 triangles / 30 runs at p95 and 2 m cells give 31,955 / 61. **Prototype 3 m with coalescing in the galley.** A draw per visible cell can make submission worse. Choose cell size per room after including CPU tests, list size, state transitions and depth ordering. The lower passage needs occlusion or mesh changes as well.

1. Build a shallow hierarchy of conservative room and cell bounds. Use front-to-back coarse depth bins, then material and contiguous runs inside each bin. Refit dynamic bounds for props and validate animated extremes offline. Test visibility against the actual camera, including roll, first-person and pushed-in cases.
2. Investigate `s100_visibilityNN` in each `s100_N_game.arc`. Require a resolved object index and multiple known positive and negative views before using it. Start with authored convex sectors and portals at solid bends, closed hatches and stairs. Traverse a conservative portal frustum with a finite recursion guard. In uncertain cases draw the superset. Use occlusion only for opaque occluders.
3. Compare an object-ID and depth reference with culling disabled. Reject lost visible objects, holes or premature reveal. For sensitive poses use a host fully clipped reference as disabling culling alone cannot reveal GE range loss. Keep navigation, hearing, triggers and partner state independent from render visibility.
4. Prototype a compact world vertex, for example 16-bit UV pair, packed color and local signed 16-bit XYZ with a checked stride. At a verified 16-byte stride, 131,122 current vertices would save **1,048,976 bytes** before extra transforms, duplication or alignment. Quantize independently per region, keep shared boundaries on an identical grid, check actual GU conversion rules with fixtures and retain floats where needed. Accept ≤0.5 pixel projection error on close geometry and ≤0.25 texel UV error at the finest approved mip. Split repeating islands safely. Avoid modulo per vertex across a seam.

### Bound projection errors before simplifying

The [GE range limit](PSP_HARDWARE.md) matters even for geometry beside the camera. The [test](../tools/graphics_guard.c) recooks `Rouka2` eight ways and tests all 802 lower-passage cameras. It clips to the near plane, flags a centered XY offset reaching 2,048 pixels, then clips an ideal polygon to the view. A flagged triangle with at least 0.5 pixel² of screen overlap counts once per frame. The last column counts the peak candidates after trivial plane rejection and guard testing, before the area filter. They may be occluded.

| Edge limit | Whole-room triangles | Vertex + index bytes | Frames flagged | Triangle-frame flags | Peak candidates |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1.38 m · current | 49,007 | 1,194,426 | 36 | 77 | 12 |
| 1.60 m | 39,642 | 1,007,916 | 85 | 182 | 16 |
| 2.00 m | 30,055 | 815,946 | 207 | 674 | 27 |
| 2.50 m | 23,209 | 678,606 | 327 | 2,017 | 33 |
| 3.00 m | 20,039 | 611,034 | 528 | 3,995 | 44 |
| 4.00 m | 15,723 | 521,442 | 618 | 6,047 | 87 |
| 6.00 m | 13,132 | 466,824 | 672 | 8,891 | 83 |
| Original edges | 10,929 | 418,134 | 740 | 18,835 | 98 |

**Do not ship a global 2.5 m threshold.** Reproduce frames 1,961 (current largest risk), 1,481 (coarser candidate), 1,751 (peak submission) and 1,967 plus free reversals and corner orbits. Distinguish near-plane disappearance from precision cracks, bad UVs, alpha, occlusion and missing assets. The model does not simulate GE float24 arithmetic, the exact near-split triangle order or a depth test.

- **Offline first.** Keep fine subdivision on traversable walls, stairs and camera-contact surfaces. Remove unnecessary splits on demonstrably distant surfaces. Evaluate conservative bounds over the swept reachable camera volumes, including camera boom collision, both shoulders, changing FOV and scripted motion. Derive a common split for adjacent edges to avoid T-junctions. Never fit only the recorded route.
- **Bounded dynamic alternative.** Precompute candidates for long edges in near cells. Classify in camera space and clip only endangered triangles into a separate fenced buffer against near and conservative side limits. Interpolate attributes before divide, preserve UV, tint, winding and shared intersections. Avoid drawing both source and replacement. Track tested triangles, emitted vertices, fallback count and time. Keep the fine mesh available for over-budget cells. Twelve or 33 candidates on this route do not establish a worst-case allocation.
- **Accept** the lowest measured total critical time with no missing pixels attributable to range loss on the review set, no new seam pop, and safe memory at the worst legal camera. If refinement costs more than it saves, retain the original split and optimize portal traversal first.

## 6. Restore the lighting and texture pipeline

### A. Recover what the current cooker leaves out

The MRL inspection counted 156 named `_BM` bindings, 47 `_MM`, 44 `_LM`, 18 `_NM`, 16 `_CM` and two effect-path bindings across the 156 selected world groups. These are binding occurrences. The [current material reader](../tools/cook.py) resolves base maps. Static vertices retain one UV pair, a grayscale directional term and float XYZ. The [galley](../tools/episode.py) adds two hand-tuned light pools. The original light distribution, per-material response and most effects are still missing.

- Store the original MRL command order, constants, flags and every texture slot in a desktop manifest. Track hypotheses separately from reviewed classifications. Start with one labeled sample per layout and material family. Produce a missing-content report by room. Detect any accidental basename collision, unresolved command, fallback material or mismatched sampler.
- Check `Sky`, `Fan`, `SkyRouka` and `Jihanki` against native deck, cargo, first passage and dining views respectively. Classify `scr`, `eff`, `disp` and `bgl` members before deciding whether they draw, collide, light or trigger. Preserve hidden states. Never draw every MOD blindly.
- Decode to full RGB and A4 before baking, filtering or quantization. Compare ETC1 individual/differential blocks, quadrant orientation, alpha nibble order, physical rows and source mip offsets against [Azahar's decoder](https://raw.githubusercontent.com/azahar-emu/azahar/2127.1/src/video_core/texture/etc1.cpp). Round-trip asymmetric color bars and text through PSP swizzle, wrap, stride and readback. Reject inconsistent dimensions or mip lengths.
- Of 78,103 selected source vertices, **26,733** have a UV component outside [0, 1]. Preserve intentional tiling. Check wrap versus clamp per axis, mirrored islands, decal borders and water scroll. Atlas only compatible surfaces. A tiled floor should retain its independent repeat or use a verified split into islands.
- Twenty-one of 60 distinct stage base maps contain four-bit alpha. The base layer of `s100_058_BM` would have essentially no coverage at the current hair threshold. `s100_blood_BM` has both extreme and intermediate values. Inspect the histogram, material flags and reference view before deciding whether a channel is cutout, blend, a mask or irrelevant. Automatic cutout for every A4 map would erase geometry.

### B. Recover baked illumination

All 44 light-map groups use two layouts, 39 with `1289500d/28` and five with `742d900e/32`. The pair at vertex +24 spans 64…32,623 over 26,046 vertices. Each room has a distinct small `Rm_*_LM` texture. Combined at mip 0 they contain 344,064 texels, or 672 KiB at 16 bits. The largest room needs 128 KiB for the native top level before mips. Prefer sampling them offline where practical.

**Coordinate experiment.** Match edges whose endpoints agree within a millimetre grid and whose packed normals have dot product ≥0.93 × 127². Keep exactly two distinct attribute records with a candidate UV separation of at least two texels at either endpoint. Bilinearly sample the decoded atlas at 25%, 50% and 75% along both sides. Compute each side's RGB mean, take the absolute difference, then average over the three points. Lower error suggests smoother illumination across a split. The [audit](../build/graphics-audit/audit.json) retains per-room results.

| Candidate mapping | Mean difference over 934 edges, 0–255 | Median |
| --- | ---: | ---: |
| U / 32768, 1 − V / 32768 | 8.069 | 3.467 |
| U / 32767, 1 − V / 32767 | 8.070 | 3.455 |
| U / 32768, V / 32768 | 18.544 | 7.821 |
| 1 − U / 32768, V / 32768 | 18.222 | 8.000 |
| 1 − U / 32768, 1 − V / 32768 | 14.475 | 6.101 |
| U / 65535, 1 − V / 65535 | 16.603 | 5.323 |

Start with the first interpretation. The first two are effectively tied. Dining has a weaker mean result with that interpretation, and the lower passage yielded only seven eligible seams. Dark unused atlas regions can create false agreement. Validate orientation with a debug chart, surface landmarks, texel centers, occluded corners and matched views in each room. Raw map brightness cannot establish the blend equation.

1. Decode `epxx_00_lightNN`, `s100_N_light` and `s100_N_filter` sidecars under `archive/game/stage/s100/`. Record field types and relationships. Test positions, cones, color ranges, falloff, room transitions and links such as `om1_door` against actual frames. Names alone cannot determine units, intensity or visibility.
2. Produce a desktop control with base only, light only, vertex color only and combined views. Test multiply plus ambient, additive contribution and alternative transfer curves. Use consistent exposure across matched cameras. Keep calibration views separate from held-out validation views. Prevent double-darkening where AO is already encoded.
3. Start with per-vertex light sampled after subdivision, using separate colors at UV seams. Preserve RGB in new midpoint generation. The current midpoint code replicates one channel, which would desaturate an earlier bake. For poor gradients or a small shadow, bake to a unique chart with gutters or use a localized second UV pass. A tiled base shared across surfaces must not receive one room's unique shadow globally.
4. Build a small irradiance and key-direction grid for moving characters. Use one dominant light, low fill and optional rim. Blend across zones with distance and hysteresis. Apply coherent fog to world and actors. The existing renderer disables fog before character drawing and uses `GU_FRAGMENT_2X` for all actors. Check clipped highlights and exposure separately on skin, cloth and the wet enemy.
5. For a moving pool of light, test projected UVs on nearby receiver triangles bounded by cone, sector and line-of-sight checks. Preserve occlusion at walls. Limit extra pass area. Test one soft floor-conforming contact shadow per visible nearby actor, split at stairs and door thresholds. Replace the current player-only patch first. Prefer authored occlusion for static recesses and a tight shadow under a key prop.

### C. Material choices at native size

**Which textures should go indexed first?** The audit recooked every retained world mip chain and matched all 60 digests against distinct EP04 texture spans. A single 256-entry RGB565 palette per chain can recover every current color word in the four maps below. The byte estimates include a full 512-byte palette and 16 × 8 texel padding for the new T8 layout. A word-for-word round trip tests representability. A working GE upload, new swizzle and filtered output still need proof.

| Map | Distinct current colors | CLUT8 plus palette | Potential saving |
| --- | ---: | ---: | ---: |
| `s100_013_BM` | 142 | 11,264 B | 10,240 B |
| `s100_027_BM` | 215 | 86,528 B | 85,504 B |
| `s100_026_BM` | 50 | 86,528 B | 85,504 B |
| `s100_blood_BM` | 246 | 86,528 B | 85,504 B |
| **Total** | | **270,848 B** | **266,752 B** |

All four came from ETC1A4. Re-evaluate after establishing whether to restore their alpha or other material information. Do not count the projected saving against a room until the right pages are resident together. Another eight maps have at least 99% of current texels among their 256 most frequent colors. Rare markings can still be crucial. On `s100_050_BM`, only 42,784 of 86,016 texels fit those top colors. Reserve it for a deliberate quality comparison. The [CLUT implementation and texture cache notes](PSP_HARDWARE.md) explain why smaller pages can still cost more when material order changes.

| Surface | First candidate | Reject if |
| --- | --- | --- |
| Door, readable signs and faces | Highest useful mip, direct color with a per-asset A/B against CLUT8. Dither once at final quantization if beneficial. | Lettering reverses or fades, skin breaks into color bands, close-up aliasing increases. |
| Corridors, rust and repeat panels | Swizzled CLUT8 with one reviewed palette shared across compatible mips. Compare 5650 on gradients. Reserve CLUT4 for sparse color sets. | Palette steps become obvious on the LCD, seams bleed, CLUT swaps erase the saving. |
| Hair, netting and thin rail cutouts | Solid scalp plus coverage-preserving alpha-tested cards. Regenerate mip coverage and dilate edge colors. Test 5551 and indexed alpha. | Silhouette loses coverage, hair blinks, the background shows through clothing. |
| Cloth, skin and wet surfaces | Retain broad diffuse. Validate normal orientation and mask channels before baking fine relief. Select one bounded moving specular pass where the camera sees it. | Relief looks inverted, highlights stick to the camera, the enemy shines through other actors or every surface looks wet. |
| Glass, grime, blood and additive lights | Separate opaque, cutout, graded-alpha and additive policies. Bake static decals where possible. Check straight versus premultiplied alpha. | Dark halos, depth fighting, cross-wall glow, transparent surfaces writing depth unexpectedly. |
| Sky, rain and mist | Verify the sky mesh. Use depth-aware rain and restrained fog before grade. Compare a distant sky plate with a simple gradient. | Rain crosses the UI, distant rails detach, blacks crush or moving pixels sparkle. |

Test **one change at a time** on a slow pan. Compare nearest-mip linear filtering with linear mip interpolation selectively. Prefer authored fog, exposure and localized illumination over large uniform tint rectangles. Trial a low-resolution additive glow from verified emitters using the 80 KiB experimental area. Keep the bright sources and opaque scene readable with glow disabled. Full-scene blur, projected reflections and expensive shadows require a specific remaining defect and measured headroom.

## 7. Actors, camera and submission

### Make the character path measurable

The [rig](../runtime/episode/rig.h) stores two influences, bind positions, normals and UVs. The renderer builds lit vertices on the CPU, writes back batches and draws the wet enemy again at equal depth. [Animation](../runtime/episode/animation.h) selects motions and blends palettes. A trial groups each batch's nondegenerate triangles by decreasing number of influencing joints, then greedily minimizes newly duplicated vertices and added joints within eight slots. It retains material and hand-variant boundaries. These are counts across **all stored variants**, not the set active in one frame.

| Actor | Rig joints | Existing batches | Single-joint batches | Largest body batch | Trial palette sizes | Duplicate body vertices |
| --- | ---: | ---: | ---: | --- | --- | ---: |
| Jill | 22 | 15 | 10 | 2,306 vertices, 18 joints | 8, 8, 8, 5 | 31 |
| Parker | 19 | 11 | 8 | 2,289 vertices, 17 joints | 8, 8, 7, 2 | 24 |
| Ooze | 20 | 2 | 0 | 1,729 vertices, 18 joints | 8, 8, 8, 5 | 60 |

- **First save work on rigid batches.** Transform validated single-joint pieces with a model matrix and retain static UV/vertex data. Compare normals, material response and attachments at every hand switch. Record how many vertices need CPU updates in each active variant.
- **Three-way trial.** Keep current scalar output as a control. Test aligned VFPU transforms and a GE path using remapped weight vectors for the palette groups above. The all-variant base draw count could go from 28 to 37 before extra passes. Budget palette commands, duplicated vertices, strip rebuilding, normal transforms and loss of the current custom shading. Measure CPU savings and increased GE occupancy together. A hybrid per actor is valid.
- **Guard every allocation.** Predict skin, highlight, UI and list demand before drawing. Count padding. Reserve the protagonist, required equipment, partner, enemy and collision-critical props first. Keep a validated lower LOD resident for overflow. A visible missing batch fails the build. Show diagnostics on an independent debug screen. Never accept a silent early return.
- **Recover detail selectively.** Compare a higher LOD for the head, free hand, held hand and close grapple only after capacity checks. Preserve suit layers and hair, attachment transforms, paired origins, head location, foot contact and action cues. Compare key removal or quantized joint tracks to full matrices in world and projected space. Suggested limits are ≤5 mm for hands and feet and ≤1 px at reviewed contacts. Preserve simulation root paths exactly.
- **Camera before scoring.** In [`camera.h`](../runtime/episode/camera.h) fit FOV, lateral offset, height and distance to door corners, rail intersections and body landmarks. Keep the boom sweep and wall rejection. Inspect full PSP side margins for early enemy reveals. Compare first-person, moving shoulder, forced near view, struggle roll and release separately. Check Parker's disappearance thresholds, partner wall occlusion and pop-in while moving through frame.

### Pass order and state contract

1. Acquire a free frame arena and only a safe backbuffer. Prepare immutable visible sets and reserves. Issue pending uploads with correct cache and transfer ordering. Compare the striped clear flag with current clear. Do not skip depth initialization.
2. Submit opaque static cells and rigid doors in coarse front-to-back bins. Include sky only through visible coverage. Submit opaque actors with consistent lighting and depth. Use a complete state descriptor for every pass, with a cached emitter suppressing identical state.
3. Draw cutouts with verified alpha thresholds and depth writes. Reuse exact positions for depth-equal secondary passes. Draw bounded shadow receivers, highlights and marks with explicit depth comparisons and depth writes disabled. Minimize screen-space overlap.
4. Sort true transparency back to front where required. Draw bounded additive effects and scene grade, then HUD and text at native size with explicitly restored tests, color and texture function. Keep fade and pause semantics. Assert known frame-end state. Add a diagnostic that randomizes prior state between passes to catch implicit dependencies.
5. Finish and tag the list. While it runs, do safe CPU preparation in another arena. Present only when complete at the intended vblank. Never overwrite the visible framebuffer, a queued vertex array, a sampled page or a live palette. Track list high-water, outstanding generations, blocked reuse and input-to-present latency. Roll back to the fenced single-list control on visual or latency regression.

Two 128 KiB command lists, two 240 KiB skin streams, two 32 KiB highlight buffers and two 144 KiB UI streams cost 1,088 KiB before alignment. A 1.50 MiB dynamic arena leaves 448 KiB for additional clipping, poses, padding and temporary work. The 5,984-byte peak of explicit inline vertex requests is **not** total list length. Measure actual bytes using [the SDK calls](PSP_HARDWARE.md) before increasing capacities or caching secondary lists.

### Performance gates on the minimum model

| Gate | Proposed starting target | Measurement |
| --- | --- | --- |
| User-visible pace | At least 99% of gameplay presentations within two refreshes per ten-minute run. No unplanned gap above 100 ms. | Record actual vblank deltas and wall time. Keep door, save and pause measurements visible. Exclude only logged load and suspend from gameplay percentiles. |
| Frame headroom | p95 work to ready-to-present <30 ms. Start with ≤20 ms CPU and ≤25 ms GE envelope, overlapping. | Measure critical path directly, excluding intentional vblank wait. Never add overlapping times or label a residual wait as total GE time. |
| CPU allocation | Simulation/AI 6 ms, animation and skin 5 ms, visibility and submission 4 ms, I/O and audio 3 ms, UI and other 2 ms | Account for preemption and separate threads. Break down worst frames and controller latency. Reallocate only from repeatable evidence. |
| Content pressure | Investigate >25k world triangles or >100 world draws. Keep transient pools within measured capacity. | Record world, actor and effect work separately. These thresholds prompt investigation, not automatic quality loss. |
| Sound and storage | Zero underruns or repeated cue events. p95 door wait <2 s, cold checkpoint to control <8 s. | Test cold and warm loads on three storage devices with audio active, then suspend and reverse travel. |
| Responsiveness | Preserve action ticks. No more than one additional refresh of p95 input-to-visible latency versus the original PSP build. | Trace sample sequence through tick, snapshot, fence and scanout. Confirm with filmed button and LCD for representative actions. |
| Stability | Preserve 3 MiB planning margin, largest contiguous allocation sufficient for pending work, no failed mandatory page, no stale frame or lost save. | Sample before and after module loads, peaks, all transitions, retries and resume. Check pool canaries and allocation counts after a long run. |

**Proposed hardware telemetry.** The current local capture manifest identifies a PPSSPP run. Hardware instrumentation must also record card, pack, executable, toolchain, profile, model, clock readbacks, power, storage, capture settings and random seed. A compact frame record links input sequence, tick range, room, object state, pose variant, CPU phase times, queue/debt, list bytes, draws, indices, binds, explicit flushes, upload bytes, writebacks, skin/clip counts, fence and vblank timestamps, save generation and audio fill. Record module memory, largest block, stack minima, page IDs and I/O start/end in separate sampled or event records. Detect dropped records. Use a small ring with segmented exports at deliberate breaks plus continuous histograms. At 96 bytes × 18,000 frames a full ten-minute trace alone takes 1,728,000 bytes. It cannot quietly occupy the 1.50 MiB staging pool.

**Test protocol.** Collect an uninstrumented or minimal-counter control and a diagnostic run. Use fixed inputs, several warmup loops and at least five paired A/B runs with alternating order, identical clocks, settings and start states. Include cold starts separately. Record median, p95, p99, maximum, consecutive misses, stall reasons and per-room distributions. For optimizations require a repeatable end-to-end benefit above measured noise or a documented quality increase within gates. Preserve raw run logs. Disable dumps, USB streaming, overlays, fast-forward, frameskip, scaling and postprocessing for timing. Capture images in separate deterministic runs.

## 8. Visual and gameplay acceptance

Use the [named capture procedure](PARITY.md#named-captures) for new work. The following paths identify the original control. Use [the Azahar take](../build/take/reference.mp4), [annotated landmarks](take.csv), [timing classification](../build/take/timing.csv), [31 image pairs](../build/parity/index.html) and [encounter videos](../build/encounter/comparison.mp4). Preserve a baseline directory before recapturing. Keep original Azahar video PTS, emulation speed, App FPS, CTM polls and PSP simulation ticks independent. Exclude slow, stale, gapped and missing intervals from pacing decisions. Review pauses and retries. Use the same source revision and report footage provenance for every comparison.

| Fixture | Current visual question | Required evidence |
| --- | --- | --- |
| [Deck](../build/parity/intro-Azahar.png) · [PSP](../build/parity/intro-PSP.png) | Does the life ring, rail, sky, wet tread and jacket read in depth? | Still and slow lateral pan. Recheck rain against foreground and the player's silhouette. |
| [Hatch](../build/parity/lock-Azahar.png) · [PSP](../build/parity/lock-PSP.png) | Is the lock recognizable, highlighted and reachable? | Matched corners, two obliques, repeat input, unlock, return, reload, and the native full-width frame. |
| [Cargo](../build/parity/landing-Azahar.png) · [PSP](../build/parity/landing-PSP.png) | Are large panels, relevant props and the exit lit and visible? | First transition with both rooms resident, a 180° turn, return and obstruction. |
| [Lower passage](../build/parity/lower-Azahar.png) · [PSP](../build/parity/lower-PSP.png) | Does the wall retain a moving light pool, stable seams and grounded feet? | Align the wall before comparing brightness. Add stairs, bend, north corridor, near wall and reverse yaw sweeps. |
| [Drain](../build/parity/inspect-Azahar.png) · [PSP](../build/parity/inspect-PSP.png) | The 3DS view is before interaction. The PSP view already shows the enemy. | Split `inspect` into pre-input, interaction, reveal and control-return landmarks. Hold this pair out of image scoring. |
| [Grab](../build/parity/struggle-Azahar.png) · [PSP](../build/parity/struggle-PSP.png) | Is the face framed, suit complete, contact convincing and escape prompt clear? | Compare wrist, shoulder, head, screen roll, prompt onset and clearance in normal, late and failed attempts. |
| [Support](../build/parity/support-Azahar.png) · [PSP](../build/parity/support-PSP.png) | Is the threat at a comparable distance and is the partner in a plausible position? | Match stage and camera before judging highlights. Check AI state, assist line of sight, cover, collision, contact, fall and retry. |

### Review method

1. Freeze the same action phase and checkpoint. Use an explicit review flag for unmatched pose, different actor count, missing prop or uncertain event. Blank unknowns. Treat the 31 pairs as coverage. Full-frame error can improve simply by darkening or changing the shot.
2. Register three or more non-collinear fixed landmarks using actual camera parameters. Aim for ≤3 px RMS landmark error on the 400 × 240 comparison view before scoring shading. Preserve original unwarped frames. Keep the whole 480 × 272 native PSP surface available. The center crop hides edge and HUD defects.
3. Mark stable regions for door paint, chain, wall, floor, skin, hair, clothing, emissive sources and shadows. Separate UI, rain, animated actors and other dynamic masks. Compare luma percentiles, clipped blacks/highlights, chroma, contrast at lettering, edge retention, silhouette overlap and seam error. Report mask area and compare to the old PSP image using the identical Azahar source. Calibrate tolerances with duplicate and near-repeat reference views before using them as release gates.
4. Capture steady holds, slow pans and fast turns. Flag single-frame background leaks, disocclusion edges, flickering rails, mip pumping, banding, delayed uploads and LOD pops. Inspect frame-by-frame and at speed on the original LCD. Reject any gameplay-relevant missing object, visible through-wall character, lost prompt, broken pose, persistent crack, or new silent draw omission.
5. Re-run `make host-check`, then `make replay-fight RUN=graphics-candidate` with the known PSP toolchain and a fresh name. Run `make review RUN=graphics-candidate BASELINE="path to control review"`. [PARITY.md](PARITY.md) describes both sticks and the focused video checks. Check both directions, interruption, defeat, victory, cold reload and manual inputs. Compare software and accelerated PPSSPP at 1× and confirm the physical target separately.

### If a frame looks wrong

| Symptom | Isolate in this order |
| --- | --- |
| Missing object or wrong picture | Draw ID → source binding and digest → material/variant → allocation counter → position and bounds → visibility test. |
| Black squares, colored blocks or old texture | Disable residency changes → fixed mip and stride pattern → unswizzled control → palette → writeback, texture flush, transfer and fence ownership. |
| Missing wall at a corner | All-visible pass → disable backface culling → near-clipped reference and guard test → shared edge topology → camera and collision sweep. |
| Sparkling or moving seams | Single material and depth pass → exact shared vertices → winding → bias and mip choice → normalized source UV and gutters. |
| Flat or overbright room | Isolate RGB base, alpha role, light atlas, vertex color, actor key, fog, exposure and grade. Verify per-room settings survive a portal. |
| Missing clothes, vanishing partner or malformed grip | Batch variant and complete stream allocation → influence bounds → pose tick and interpolation → culling → camera distance → alpha and depth. |
| Slow reaction or missed escape | Physical sample history → consumed command edges → simulation debt → gesture timing → save/I/O stall → GE fence → presentation queue. |

## 9. Implementation order and stop conditions

Estimates are **person-days for the present seven-room section**, including local tests. They assume the existing converter, replay, recordings and access to a representative PSP. They are planning ranges. Re-estimate after the door and hardware baseline. Keep unrelated content expansion out of this milestone.

| Work package | Owner · effort | Depends on | Exit evidence |
| --- | --- | --- | --- |
| A · Baseline and instrumentation | Platform + QA · 3–5 | Current EP04 | Preserve screenshots and hashes, log real clocks, list bounds, audio, memory and latency. Run the three stress scenes. |
| B · Asset identity and hatch | Tools + graphics + gameplay · 5–9 | Baseline snapshots | Versioned prop record, exact MRL bindings, door and links in place, paired trigger tests, no old panels on the first portal. |
| C · Fixed clocks and ownership | Platform + gameplay · 4–8 | A | Input edge, pose, pause and save tests pass under stalls. Guarded buffers and explicit resource lifetimes. |
| D · Room and texture residency | Tools + platform · 6–12 | B schema, C lifetime rules | Both sides of a streamed portal, measured hot pages, failure rollback, then the six transitions within RAM limits. |
| E · Visibility and clip stability | Graphics + tools · 5–10 | A, B | Galley and passage A/B with coverage reference, verified portals, depth and seam tests. |
| F · Material, lighting and atmosphere | Technical art + graphics · 7–14 | B, D, E | Deck, lower passage and galley approvals. Light UV and masks verified. Remaining route audited and graded. |
| G · Actor, camera and submission optimization | Animation + platform · 5–10 | C, E, F reference images | Scalar/VFPU/GE comparison, bounded frame arenas, tested contact poses and latency. |
| H · Integration and certification of this slice | QA + engineering · 5–10 | B–G | Complete evidence matrix, slow media, battery, recovery and physical stability gates passed. |

**Total planning range · 40–78 person-days.** This applies to the current section and excludes subsequent episodes, full cinematics, Raid and distribution. Hardware access and unresolved data fields can move the range. Begin B's offline prop fixtures while collecting A. Do not defer the visible hatch correction behind a renderer rewrite.

**First review to schedule.** Demonstrate the hatch before/after from locked, focus, release, open and return states. Supply per-state object IDs, draw counts, texture and mesh bytes, event sequence, native captures, and a PSP-1000 timing trace or an explicit pending-hardware label. If identity or placement is wrong, fix that before tuning sheen. If immersion improves but performance fails, identify the limiting stage in the trace before reducing detail.

**Optimization order under pressure.** For CPU stalls, prioritize culling hierarchy, state batching, rigid pieces and cache-friendly dynamic writes. For GE stalls, remove invisible work, then redundant full-screen blends, then reduce optional highlight and glow area. For memory pressure, evict cold mips, retire stale pages and compress suitable palettes. For storage stalls, shrink requests, move prefetch earlier and protect sound. Never trade away collision, animation contacts, input windows, AI, checkpoint safety or the legibility of the next action.

**Before extending the engine** run 100 bidirectional transitions, 50 suspend/resume cycles, interrupted saves and a four-hour mixed soak on PSP-1000. Retest the later models, including Go storage and offline E1000. Use [the stage inventory](stages.csv) to exercise a dense later stage, water, another lighting regime and a boss. Check that the room, prop and actor abstractions generalize without special-case renderer code. Only then promote choices into the [wider port schedule](PORT_PLAN.md).

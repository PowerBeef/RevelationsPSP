# RevelationsPSP project instructions

Work from the repository root. The playable Episode 1 prototype covers seven rooms from the boarding deck to the first galley encounter. Its interactive build is `build/Episode1/EBOOT.PBP`. Plain `make` builds the older deck viewer. For a [private playtest demo](README.md#private-playtest-demo), `make demo` builds a standalone EBOOT and `make demo-kit RUN=<fresh-name>` exports both ZIPs. `make demo-iso RUN=<fresh-name>` builds the self-contained movie ISO under `build/isos/`.

Start with [the development workflow](docs/DEVELOPMENT.md) and `make help`. [README](README.md) owns current controls and setup. [Parity](docs/PARITY.md) owns reference evidence. [Implementation](docs/IMPLEMENTATION.md) owns the EP16 runtime, measurements and device protocol. [Graphics overhaul](docs/GRAPHICS_OVERHAUL.md) preserves the EP04 investigation and original budgets. [Hardware](docs/PSP_HARDWARE.md) explains platform tradeoffs. The [roadmap checkpoint](docs/PORT_PLAN.md#ep16-checkpoint) lists verified progress and open tests. [Port plan](docs/PORT_PLAN.md) also covers later production. Resolve discrepancies against the current code and fresh evidence.

## Returning to the project

Follow [the restore checklist](docs/DEVELOPMENT.md#resume-from-a-fresh-clone) before rebuilding or recording. Enable the source hooks in each clone. The active checkpoint is **EP16 Playtest 02**. Use the [current roadmap](docs/PORT_PLAN.md#resume-ep16) for the next test. Earlier handoffs under `build/` describe their capture date and may refer to a vanished SDK, uncommitted source or runs that have since completed.

If restored, verify `make replay-check RUN=ep16-playtest02-suit-resume` and use the matching completed review as the baseline. Preserve the interrupted profile separately. Without private evidence, run the source checks and identify missing inputs explicitly. Do not manufacture a replacement take, claim old measurements as fresh, or reuse a previous run name.

## Start each change

1. Check `git status --short --branch`. Preserve unrelated work, existing takes, emulator profiles, baselines and saves. Run `make doctor` when the environment or local inputs are uncertain. Missing optional equipment only affects checks that need it.
2. Identify one observable difference, its room or event, starting inventory, input, expected outcome and failure case. Reuse an existing reviewed run before recording more. Separate direct observations, conversion hypotheses, PSP design choices and pending hardware tests.
3. Reproduce the difference in the smallest fixture. Save a baseline **before** changing a runtime, converter or pack. Use a completed `build/reviews/<id>/` directory. For an uncatalogued run in `build/memstick` use `make review RUN=legacy` and mark executable provenance unknown.
4. Change the shared implementation and add a regression test. Keep independent experiments switchable. Compare equivalent attempts at the same event and pose. A route waypoint, changed camera, looser threshold or refreshed expected result can conceal a defect.
5. Run the checks relevant to the change below. Report what ran, what changed, the local review path, unresolved differences and any unavailable manual or hardware evidence. Update the guide that owns the changed behavior.

## Choose checks by impact

| Change | Verify |
| --- | --- |
| Documentation, workflow, synthetic fixtures | `make check` works in a source-only Git clone. Exercise changed commands in their real environment when available. |
| Card reader, cooker, pack or runtime | `make host-check` runs the local host suites and graphics audit. Use `make audit` for inventory and stage changes and `make movies` for movie work. Check that dependency edits cause the right recook and relink. |
| Playable game, graphics, level geometry or converted content | `make replay RUN=<fresh-name>` builds interactive and full-route versions, then runs PPSSPP. Follow with `make review RUN=<same-name> BASELINE="<prior-review-folder>"`. Omit BASELINE on the first review. |
| Combat, partner, animation, camera, audio or timing | Use `make replay-fight` in place of `make replay`. It also builds and captures defeat, retry and victory on a separate stick. Review the continuous clips and frame-level traces. |
| Controls, prompts, save/load or navigation | Exercise real inputs and off-route movement separately. Check interruption, return travel, cold boot and prior save compatibility as relevant. |
| Visual change, lighting, texture, geometry or visibility | `make gallery-check` and `make gallery-coverage-check` with separate fresh RUN names. Inspect native views and moving replay. Use `make gallery-suit-check` for suit color after a cold start. It also runs as part of `make gallery-accelerated-check`. Use `make recovery-check` for archive or loader changes. |
| Galley aim | Check the refrigerator note and backsplash in `aim00` to `aim53`. Surface comparisons check the uninterrupted 51-frame segment. Preserve room-local drawing, global collision and camera continuity. |
| Movies | `make story` prepares the three optional local `.RVM` files. Use `make story-quick` for skip and recovery and `make story-check` for the six full streams with separate fresh RUN names. Recheck with `make story-verify`. Use `make story-reference` to compare picture phase against the local take. Gameplay replays omit movies. |
| Performance or memory claims | Run `make profile-run` and `make soak-run` separately from captures. Use the [physical test protocol](docs/IMPLEMENTATION.md#physical-psp-protocol). Report host counts, PPSSPP and console results separately. |

Keep `CC` on the host compiler. Set `PSPDEV` and prepend `$PSPDEV/bin` to PATH. Verify `psp-config --pspsdk-path`. Use a persistent PSPDEV installation. The original temporary SDK and its local compiler wrapper are gone. Set `PSP_CC` only if the installed toolchain needs an available wrapper. The smoke and gallery build targets alone do not run an emulator. Use the explicit run or comparison targets for GUI sessions. Launch PPSSPP with window-server access. Avoid running two emulator captures simultaneously.

## Engineering rules

Use the [symptom and source map](docs/DEVELOPMENT.md#find-the-source-of-a-difference) to locate the converter, runtime path and regression fixture for a reported problem.

- **Source identity.** Read the US card through `tools/card.py`. Match archive, full internal path, type, occurrence and material binding before deduplication. Check bounds, units, winding, UVs, alpha meaning, mip strides and joint space. Keep the [converter modules](docs/IMPLEMENTATION.md#pack-and-memory), runtime readers, shared includes, pack version, hashes and audit tools in sync. Recheck the resident prefix, page directory, PSAR split, embedded program and source identity. Preserve the offline study of archived packs. A similar name or stride is insufficient evidence.
- **Gameplay.** Keep the 30 Hz simulation in `runtime/episode/` shared across play and replay. Preserve input edges, deterministic event order, root movement, attachment timing and collision independently of draw visibility. Test both directions and blocked corners in `tests/geometry.h`. Exercise failure, retry, victory, partner obstruction and contact in `tests/encounter.h`. Keep live `REVE02`, private playtest `REVE02DEMO` and disposable `REVE02TEST` separate.
- **Graphics.** Target PSP-1000, 480 × 272, 32 MiB main RAM and 2 MiB GE memory. Account for the embedded pack once, dynamic buffers, overlap and the 3 MiB planning margin. Check the hatch for asset identity, lower passage for clipping and galley for actor pressure. Inspect native full width, both comparison views and motion. Treat 25,000 world triangles and 100 world draws as investigation triggers.
- **Reference.** Use standalone Azahar on Apple Silicon. Follow [the capture guide](docs/PARITY.md#record-another-take-on-this-mac) for the app bundle, external window recording, audio, CTM and visible speed and App FPS. Keep video PTS, controller polls, emulation speed, game FPS, PSP ticks and vblanks distinct. Exclude slow or uncertain intervals. Review flagged usable spans for pauses and retries.
- **Parity.** Keep `runtime/episode/main.c`, `tools/parity.py` and `docs/take.csv` aligned. Investigate input fixture drift. Preserve unmeasured fields. A named review needs the captured executables and matching source until the review finishes. The 35 pairs show coverage and seven HUD intervals check timing within three ticks. Compare the five drain phases separately. Review the original pose, camera and inventory before judging fidelity.
- **Preservation.** Use fresh names and isolated test sticks. `make replay-check RUN=<name>` verifies stored evidence offline. Only a finished `review.json` marks a successful automated review. Use the adjacent `review.md` to record manual observations and the decision. Never clean all of `build/`. It holds the original take and irreplaceable evidence.

## Keep Git source-only

Keep card images, original or converted assets, media, saves, profiles, generated packs, reports with media and all executables local, including EBOOTs and ISOs with embedded assets. Never publish them via Git, LFS, issues, releases or CI. Use the [project hooks](README.md#source-only-checkout), explicit paths and `make source-check`. Review the staged diff and outgoing history. If a new source path is ignored, review `.gitignore` and `tools/check_source.py` together. Avoid force-adding files or bypassing hooks.

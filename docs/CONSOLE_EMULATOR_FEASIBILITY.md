# Console Emulator Feasibility Assessment

**Assessment date:** 2026-12-08  
**Purpose:** Select technically credible implementation paths without overstating compatibility or bypassing licensing review.

## Executive decisions

| Target | Current upstream candidate | Technical assessment | vR decision |
|---|---|---|---|
| PSP | PPSSPP | Mature cross-platform C++ HLE emulator with JIT backends for x86/x64/ARM/ARM64 and Android-capable OpenGL ES path | Preferred production-core candidate, pending license/distribution approval and ABI adapter spike |
| PS3 | RPCS3 | Mature but high-complexity desktop emulator for Cell PPU/SPU and RSX; upstream targets Windows/Linux/macOS/FreeBSD | Desktop-only feasibility track; not an Android production target |
| PS4 | shadPS4 | Active early-stage desktop emulator; upstream reports some titles reaching gameplay, with Windows/Linux/macOS/FreeBSD target set | Desktop-only feasibility track; do not promise broad compatibility |
| PS5 | KytyPS5 | Active early-stage translation/emulation project; Windows/Linux primary, macOS experimental; compatibility and boot reliability still evolving | Research-only; track upstream evidence, no vR integration commitment |

This assessment changes the PSP implementation strategy: completing a full PSP emulator from the current in-house CPU subset would duplicate a large body of existing HLE, graphics, audio, timing, and compatibility work. The current code remains useful as a learning/reference subsystem and for testing the runtime boundary, but should not be mistaken for a route to near-term commercial-game compatibility.

## PSP: PPSSPP integration is the preferred path

PPSSPP documents:
- C++ implementation and JIT/dynarec targets for x86, x64, ARM, ARM64, RISC-V and LoongArch64.
- Android viability on stronger ARM devices with OpenGL ES 2.0 support.
- GPL-2.0-or-later licensing.
- HLE simulation of the PSP OS, with a substantial automated test suite called pspautotests.

Sources:
- https://www.ppsspp.org/docs/development/getting-started/
- https://github.com/hrydgard/ppsspp

### Proposed integration spike

1. Pin an exact PPSSPP upstream commit; do not track a floating branch.
2. Produce a source/dependency license inventory and SBOM for that revision.
3. Identify the smallest supported headless/core integration surface; avoid copying the PPSSPP UI.
4. Build a native Android proof-of-integration using the NDK and the same ABI boundary as vR.
5. Adapt content, input, audio, graphics surface lifecycle, pause/resume, save/state, and diagnostics.
6. Run PPSSPP's headless tests and a legally obtained homebrew test set.
7. Measure frame pacing, CPU/GPU utilization, thermal behavior, memory, and audio on declared Android devices.
8. Keep the current in-house CPU tests as independent regression tests; do not route user launches to that partial core.

### License gate

PPSSPP is GPL-2.0-or-later. vR currently has no explicit root LICENSE file, and LICENSING.md requires a project license/distribution decision before integrating or distributing third-party emulator code. No source is vendored and no project license is changed by this assessment.

A process boundary is not an automatic license exemption. Legal review must cover the actual linking, packaging, distribution, notices, source availability, and dependency obligations before shipping a combined product.

## PS3: RPCS3

RPCS3 is an established C++ PlayStation 3 emulator/debugger with Windows, Linux, macOS, and FreeBSD targets. Its repository states that most files are GPL-2.0-only, with file-level exceptions possible.

Sources:
- https://github.com/RPCS3/rpcs3
- https://rpcs3.net/quickstart

### vR decision

- Do not attempt to extend the PSP core or write a PS3 core as a small incremental feature.
- Keep PS3 behind a separate core package and platform capability gate.
- First prototype on a supported desktop host; document CPU instruction requirements, SPU scheduling, RSX/Vulkan behavior, firmware requirements, and measured compatibility.
- Android support is not assumed. A port would require a separate architecture/performance study and would not be a dependency of the Android PSP release.
- Audit RPCS3's exact revision and all per-file/third-party licenses before any integration.

## PS4: shadPS4

shadPS4 describes itself as an early-stage C++ PlayStation 4 emulator for Windows, Linux, macOS, and FreeBSD. Its current project documentation says some titles can reach gameplay, while warning that the project is early and not flawless. The repository identifies GPL-2.0 licensing.

Sources:
- https://github.com/shadps4-emu/shadPS4
- https://github.com/shadps4-emu/shadPS4/blob/main/README.md

### vR decision

- Treat shadPS4 as the primary PS4 research candidate, not a production dependency.
- Run a pinned desktop build and record reproducible boot/gameplay results on specified hardware.
- Audit graphics translation, shader cache, system software, controller, audio, save, and content lifecycle integration.
- Do not make Android compatibility claims from desktop results.
- Require an independent license and dependency review before distribution.

## PS5: KytyPS5 research only

KytyPS5 is an active C++ PlayStation 5 translation/emulation project. Its repository identifies GPL-2.0 licensing, names Windows and Linux as primary platforms, and describes macOS as experimental. It also warns that compatibility, stability, and performance vary between versions.

Sources:
- https://github.com/KytyPS5/KytyPS5
- https://github.com/KytyPS5/KytyPS5/blob/main/README.md

### vR decision

- Maintain a research-only record of upstream releases, compatibility reports, architecture changes, and build requirements.
- Do not vendor code, promise support, or allocate PS5 production milestones yet.
- Reassess only when a pinned upstream revision has reproducible boot/gameplay evidence on the intended vR host platforms and has passed licensing review.

## Platform strategy

The Android-first product plan remains valid for the PSP path. It is not a credible basis for claiming PS3/PS4/PS5 support on Android.

Recommended product split:
- Android: PSP production path first.
- Windows/Linux desktop: separate feasibility and integration tracks for PS3, PS4, and later PS5.
- macOS: evaluate per-core and per-backend support; do not infer support from a shared C++ codebase.
- iOS: separate policy, executable-memory/JIT, graphics, packaging, and store feasibility gate.

The shared vR shell, library, input profiles, save inventory, diagnostics, and core ABI can remain common. Emulator engines, graphics semantics, timing, system services, and compatibility must remain console-specific.

## Exit criteria

No console is marked production-ready until:
- A pinned core build is reproducible.
- License/provenance/SBOM and distribution obligations are approved.
- Homebrew and lawful test content boot and execute.
- Compatibility results include exact core revision, content hash/identity, host hardware, OS, driver, settings, and logs.
- Input, audio, graphics, pause/resume, shutdown, and save workflows pass.
- Performance and thermal measurements pass on the declared device matrix.
- The UI only advertises capabilities actually present in the installed core.

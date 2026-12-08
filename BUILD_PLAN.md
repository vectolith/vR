# vR Engineering Build Plan

## Working rules
- Deliver vertical slices, not disconnected scaffolding.
- Keep Android and PSP as the first production path.
- Require feasibility gates before committing to later-console production work.
- Record architectural changes in `docs/adr/`.
- Pin upstream revisions and preserve license notices.
- Do not claim support without reproducible test evidence.
- Never commit proprietary game/firmware content or keys.

## Initial work sequence

### Foundation
1. Establish Android Gradle project and native CMake workspace.
2. Add CI for formatting, lint, native compilation, and unit tests.
3. Record ADRs for UI, runtime boundary, ABI, graphics, and upstream integration.
4. Create dependency/license inventory and SBOM process.
5. Define signed core manifest and package verification.

### Runtime contracts
6. Define versioned C ABI, capability negotiation, ownership, and threading.
7. Define manifest schema and validation tests.
8. Implement core registry and discovery.
9. Implement session lifecycle state machine.
10. Implement structured errors, logs, and diagnostics.
11. Build a mock core for ABI/lifecycle tests.
12. Decide in-process vs isolated core host using documented criteria.

### Android shell
13. Build console navigation and controller-first focus behavior.
14. Implement storage picker and library scanner.
15. Add SQLite schema and migration tests.
16. Add game detail and launch validation.
17. Implement controller discovery, normalized input, and per-game profiles.
18. Implement settings and diagnostics screens.

### Native host services
19. Add Android native bridge and app lifecycle integration.
20. Add audio abstraction and timing tests.
21. Add graphics capability detection and Vulkan initialization probe.
22. Add frame pacing and presentation diagnostics.
23. Add save path abstraction and backup/restore tests.

### PSP vertical slice
24. Complete PSP feasibility and upstream license review.
25. Establish lawful local test corpus and test-content policy.
26. Implement/integrate CPU execution and memory subsystem.
27. Add instruction and memory mapping tests.
28. Implement timing, interrupts, and system services.
29. Implement graphics, audio, and input incrementally.
30. Add deterministic regression tests where feasible.
31. Add benchmark harness and baseline measurements.
32. Complete device matrix, security, and release-readiness reviews.

## Core ABI checklist
- [ ] ABI version and struct-size fields
- [ ] Stable core identity/build version
- [ ] Supported systems/content types
- [ ] Required/optional host capabilities
- [ ] Allocator and ownership contract
- [ ] Threading and callback contract
- [ ] Content handle lifetime
- [ ] Session lifecycle and cancellation
- [ ] Stable structured error codes
- [ ] Logging and redaction policy
- [ ] Input contract
- [ ] Graphics resource ownership
- [ ] Audio output contract
- [ ] Save/state schema metadata
- [ ] Capability negotiation
- [ ] ABI compatibility tests

## Definition of done
A task is complete only when implementation is committed/reviewed, relevant tests pass, failure paths are handled, security/privacy are addressed, docs/notices are updated, platform behavior is verified or marked unverified, and no placeholder is represented as working functionality.

## First release gate
The first release candidate is Android PSP-focused. Do not show PS3/PS4/PS5 entries as playable unless a functioning core exists and has a published compatibility status. Experimental features must be labeled and disabled when host requirements are unmet.

## Implementation checkpoint — 2026-12-08

- [x] Android Gradle application module and Compose dashboard.
- [x] SAF-based game-file selection and persisted URI library.
- [x] JNI bridge and native runtime bootstrap.
- [x] Versioned C ABI for core descriptors, callback tables, registration, enumeration, and sessions.
- [x] PSP integer CPU interpreter subset and host-native CMake test executable.\n- [x] PSP RAM/VRAM/scratchpad memory bus with cached/uncached aliases and CPU integration.\n- [x] Validated ELF32 MIPS PT_LOAD loader with executable-entry checks and BSS zeroing.
- [x] Android native build links the PSP CPU library.
- [ ] Complete Allegrex instruction coverage and exception model.
- [~] Implement base PSP RAM/VRAM/scratchpad map and KSEG aliases; MMIO, cache behavior, interrupts, timers, DMA, and scheduler remain open.
- [~] Add basic ELF32 MIPS PT_LOAD loading and BSS initialization; PRX relocations, imports/exports, module startup, graphics, audio, and media loading remain open.
- [x] Implement and test generic core registry and session lifecycle with a mock core.\n- [ ] Register a complete PSP core through the core API.
- [ ] Launch and validate legally obtained PSP homebrew/test content on Android devices.

The native CPU test executable was built locally with CMake/GCC and passed its current test suite. The Android Gradle build has not yet been verified in CI; the repository workflow is configured, but no GitHub Actions run was returned during this session.


### CI checkpoint — 2026-12-08

The first observed Android workflow run (#24) failed before build steps. The setup action attempted to install the obsolete Android SDK package `tools` and stopped before native CMake tests or APK assembly. The workflow now overrides the action's default package list and requests `platform-tools` only. A subsequent run for the corrected workflow commit has not yet appeared in the Actions run lookup, so Android build status remains unverified.


### Runtime implementation checkpoint — 2026-12-08

The runtime has moved beyond a bootstrap-only API. The portable `engine/runtime` library now provides:
- Versioned core descriptors and callback tables with ABI/struct-size validation.
- Duplicate-ID rejection and deterministic core enumeration.
- Session creation against registered cores.
- Explicit content-load, start, pause, resume, stop, and destroy operations.
- Guarded session state transitions and callback-failure propagation.
- Host-native mock-core tests for registration, lookup, lifecycle order, and invalid transitions.

Android JNI links this same portable runtime library, avoiding a separate Android-only implementation. The PSP CPU interpreter remains unregistered because it is not a complete emulator core.

### Storage adapter checkpoint — 2026-12-08

The ISO9660 reader no longer requires a fully resident disc image. The new portable `emulators/psp/storage` library provides:

- A `PspBlockSource` random-access read contract with explicit bounds and failure statuses.
- `PspMemoryBlockSource` for zero-copy views over caller-owned bytes (fixtures, small synthetic images).
- `PspFileBlockSource` backed by seekable file reads for on-disk images.
- `PspIso9660Image::open(PspBlockSource&)` with on-demand sector reads, plus `read_file` into a caller buffer and `file_size`.
- Bounded directory reads (4 MiB cap) so a hostile extent cannot force an unbounded allocation.

Native storage tests cover offset reads, bounds rejection, closed-source refusal, and missing files; ISO9660 tests now exercise memory- and file-backed sources end to end. CSO/ZISO decompression and ISO-backed executable loading remain open.

### Android CI diagnosis

The previous Android CI run passed Android SDK setup, native compilation, and the PSP CPU test, then failed during Gradle dependency validation. Compose BOM `2026.09.00` selected Compose 1.12.1, which requires AGP 9.1 and compileSdk 37. The app uses AGP 8.11.1 and compileSdk 36, so the BOM is pinned back to `2025.10.01` to keep the dependency graph compatible with the existing toolchain. The latest CI run is validating this change together with the new runtime tests.

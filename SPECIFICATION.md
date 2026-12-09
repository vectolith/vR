# vR Product Specification

**Status:** Baseline specification. **Initial platform:** Android. **Targets:** PSP, PS3, PS4, PS5.

## Product definition

vR is a unified gaming-console application that organizes a user's legally obtained game files and launches them through independent emulator engines. The product should feel like a dedicated console interface, not a collection of unrelated emulator utilities. The shared shell does not imply shared emulation internals.

## Goals

- One game library, launcher, session manager, settings system, and console-oriented UX.
- Android-first delivery; Windows, Linux, macOS, and iOS are later platform tracks.
- Independent console-specific emulator cores behind a versioned interface.
- Game discovery/import, metadata, artwork, platform filtering, and launch validation.
- Configurable physical/touch controls and per-game profiles.
- Save management, diagnostics, compatibility reporting, and capability-aware core availability.
- Local-first operation and reproducible, auditable builds.

## Non-goals

- Claiming all four systems are currently emulated or universally playable.
- Guaranteeing PS3/PS4/PS5 emulation on Android or low-power devices.
- Shipping games, proprietary firmware, BIOS/system software, or console keys.
- Treating all console CPU architectures as one generic emulator.
- Promising online multiplayer, cloud saves, achievements, or account services in the first release.
- Uploading user files, saves, library metadata, or telemetry by default.

## Target platforms

**Android** is the first application target, using a native Kotlin/Jetpack Compose shell and native runtime integration where required. Device support is determined by measured CPU, GPU, memory, OS, driver, thermal, storage, and execution-policy capabilities.

**Windows, Linux, and macOS** are planned tracks requiring platform-specific UI/system integration and validation. An initial **iOS SwiftUI shell** is available for library import and settings; emulator-core integration remains subject to feasibility review for JIT/executable-memory restrictions, file access, packaging, and store rules.

## Console targets

### PSP — first production target
The PSP uses a MIPS-based Allegrex CPU, vector floating-point functionality, and the PSP Graphics Engine. The core must address CPU execution, memory, interrupts, timers, media, audio, graphics, input, and system services. Start with a narrow vertical slice and expand coverage using repeatable tests.

### PS3 — advanced target
The PS3 uses Cell: a PowerPC-derived PPU and SPUs, plus the RSX graphics processor. It needs a separate CPU/SPU scheduling, graphics, synchronization, and system-software strategy. It is not an extension of the PSP core.

### PS4 — advanced target
The PS4 uses an AMD x86-64 CPU and GCN-derived graphics architecture. OS behavior, graphics translation, synchronization, shader handling, and system software make this a substantial independent project. Require a feasibility prototype before production commitment.

### PS5 — research target
The PS5 uses AMD Zen 2 and RDNA 2-derived technology with complex system software and security. Keep it research-only until a lawful, functioning prototype and repeatable validation demonstrate feasibility. Do not promise a release date.

## Application experience

1. **Dashboard:** recently played, pinned titles, platform filters, library status.
2. **Library:** user-selected directories/files, scan, identify, deduplicate, metadata and artwork.
3. **Game details:** title, platform, artwork, file locations, compatibility, settings, launch.
4. **Core manager:** installed cores, versions, supported systems, capabilities, errors.
5. **Input:** controller discovery, mapping, dead zones, touch controls, per-game profiles.
6. **In-game overlay:** pause/resume, input, supported save/state operations, safe exit.
7. **Save manager:** native saves vs emulator states, timestamps, core/version compatibility, backups.
8. **Settings:** graphics, audio, display, performance, storage, privacy, updates.
9. **Diagnostics:** actionable explanation when a core/title cannot run.
10. **Accessibility:** scalable text, focus states, controller-first navigation, touch alternatives.

## Functional requirements

**Library/content:** use platform file pickers; never modify source game files during scan; validate imports; report unsupported/corrupt formats; hash locally if needed; metadata retrieval is opt-in and never uploads game binaries.

**Core lifecycle:** discover/register; negotiate ABI and capabilities; validate content; initialize/load/run/pause/resume/stop/unload; return structured errors; clean up safely.

**Input:** normalized host input with console-specific mapping; touch and external controllers on Android; per-game profiles; deterministic polling where needed.

**Graphics/audio:** capability-based backend selection; per-core rendering semantics; frame pacing; supported scaling/aspect settings; synchronized audio and underrun diagnostics; handle display rotation and audio focus.

**Saves:** distinguish native saves from emulator snapshots; record core identity/version and state schema; validate before loading; backup/recovery; never assume cross-version or cross-core state compatibility.

**Security/updates:** verify package signatures/integrity; validate archives and paths; no arbitrary host command execution; diagnostics local by default; explicit consent for uploads.

## Non-functional requirements

- Crash-safe session cleanup and bounded memory use.
- UI responsiveness independent of emulation execution.
- Reproducible builds, dependency pinning, automated tests.
- Observability for frame-time distributions, FPS, CPU/GPU, memory, thermals, audio underruns, and crashes.
- Complete dependency notices and license obligations.

## Capability model

Inspect CPU ISA/features, memory, GPU/API/driver features, OS restrictions, JIT policy, storage, thermal state, and core-specific requirements. Report capability as supported, limited, experimental, or unavailable; do not rely on a simplistic device whitelist.

## Android PSP first-release acceptance

- Installs and works on a declared device matrix.
- Library, details, controller mapping, launch, pause/resume, and clean exit pass tests.
- Implemented PSP subsystems pass unit, integration, and regression suites.
- Save data/settings survive restart; crash recovery is tested.
- No game or firmware content is bundled.
- Compatibility/performance claims include methodology and measurements.
- Privacy, security, and third-party license reviews pass.

## Decisions requiring evidence

UI strategy for desktop, upstream core selection, Android minimum version, metadata provider, core packaging/update model, shared-vs-native desktop UI, and iOS feasibility must be recorded as ADRs before becoming commitments.
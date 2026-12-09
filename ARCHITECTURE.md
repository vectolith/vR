# vR System Architecture

## 1. System model

vR is a shared application shell and service layer connected to independently implemented or integrated emulator cores.

```text
Platform UI
  └── Application services
      ├── Library / metadata
      ├── Core registry / capability negotiation
      ├── Session manager
      ├── Input / controller profiles
      ├── Save and state manager
      ├── Settings / diagnostics / updates
      └── Core host + versioned core ABI
          ├── PSP core
          ├── PS3 core
          ├── PS4 core
          └── PS5 research core
              └── Platform and hardware abstraction
                  ├── CPU/memory facilities
                  ├── Graphics
                  ├── Audio
                  ├── Input
                  └── Storage/threading
```

The core host may be in-process or isolated in another process where platform support and performance make that practical.

## 2. Proposed technology baseline

- Android UI: Kotlin and Jetpack Compose.
- iOS UI: SwiftUI with platform-native document access and display preferences.
- Native emulation/runtime: C++20 baseline; adopt C++23 only when toolchains allow.
- Rust for supporting services only where a clear safety/boundary benefit exists.
- CMake/Ninja for native builds; Gradle for Android packaging.
- Vulkan where available; Metal and Direct3D 12 platform adapters.
- Evaluate SDL3 for desktop window/input/audio portability.
- SQLite for application metadata.
- Versioned C ABI for core integration.
- Native unit/integration tests, Android instrumentation, and device testing.

Treat this as a proposal; material changes require ADRs.

## 3. Proposed repository layout

```text
apps/{android,desktop,ios,macos}/
engine/{runtime,core-api,core-registry,session-manager,process-supervisor,scheduler,diagnostics}/
emulators/{psp,ps3,ps4,ps5}/
integrations/{ppsspp,rpcs3,shadps4,ps5-research}/
graphics/{api,vulkan,metal,d3d12,shaders}/
platform/{android,windows,linux,macos,ios}/
services/{library,metadata,input,saves,settings,updates}/
shared/{types,utilities}/
tests/{unit,integration,compatibility,performance}/
tools/
docs/adr/
scripts/
```

These are intended boundaries, not a claim that the directories or components already exist. Add them as implementation begins.

## 4. Core ABI

The boundary must be versioned and C-compatible. Do not expose C++ classes, exceptions, standard-library types, compiler-specific types, or ambiguous pointer ownership.

Minimum operations:
- Query ABI version, core identity, supported systems/formats/features.
- Query required and optional host capabilities.
- Create/destroy instance; initialize/shutdown.
- Load/unload content; run bounded execution slices.
- Pause/resume; receive normalized input; configure options.
- Return structured status/errors.
- Enumerate and serialize supported state formats.

Production contract must also specify struct-size/version fields, allocator ownership, thread/callback rules, cancellation, shutdown semantics, stable error codes, graphics/audio/input resource ownership, content-handle lifetime, state schema, and optional function discovery.

Opening a shared library is not sufficient validation. Verify identity, ABI, capabilities, integrity, and package provenance before loading content.

## 5. Session lifecycle

`registered → validated → initializing → ready → running ↔ paused → stopping → stopped`

Failure paths must retain structured cause and cleanup status. Test repeated start/stop, backgrounding, audio focus loss, controller disconnection, cancellation, and process termination. The session manager owns high-level lifecycle; each core owns its emulated machine state.

## 6. Execution and graphics

Keep UI work off emulation-critical threads. Define thread ownership and callbacks. Bound work per frame/slice. Do not block UI on scanning, shader compilation, or state compression. Pause/cancel/shutdown must not race unsafe destruction.

Host graphics APIs are not equivalent to console GPUs. Each core retains its own translation/rendering semantics, synchronization, shader behavior, and timing. Backend abstraction must expose capabilities and resource ownership without flattening console-specific behavior.

## 7. Data model

SQLite stores application metadata: game identity, content URI/path, detected platform/format, local size/timestamp/hash, selected core/settings, play history, save inventory, state metadata, compatibility observations, and diagnostic references. Do not store game binaries or firmware blobs in the database. Use platform storage APIs rather than assuming stable filesystem paths.

## 8. Security boundaries

Treat game files, archives, metadata, artwork, saves, states, and core packages as untrusted. Validate archive paths/sizes; verify package signatures/hashes; use least privilege for isolated core hosts; prevent arbitrary command execution and traversal; keep imported content read-only unless required; separate user data from cache; make telemetry opt-in; do not allow network access from cores without documented need and user approval.

## 9. Observability

Use structured logs with stable component names, severity, error codes, session identifiers, and timestamps. Redact paths and identifiers where appropriate. Track frame-time distributions, FPS, CPU/GPU where available, memory, thermals, audio underruns, load time, crashes, and session duration. Do not transmit diagnostics automatically.

## 10. Candidate integrations

PPSSPP, RPCS3, and shadPS4 are candidates for technical and license review, not automatic dependencies. Verify exact revision, license, dependency obligations, platform support, build reproducibility, maintenance strategy, attribution, and test results before adoption. PS5 remains research-only until a credible lawful path exists.
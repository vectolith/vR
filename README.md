# vR

vR is a unified emulation console application. The Android application foundation now includes a native core registry/session lifecycle and an early PSP CPU interpreter subsystem. It is not yet a playable emulator.

## Implemented

- Android application module using Kotlin and Jetpack Compose.
- iOS application shell using SwiftUI with document import, a persistent local library, and display-rate preferences.
- Console-style dashboard with explicit development/research platform statuses.
- Android lets users request 60 Hz or 120 Hz display refresh; actual frame rate depends on device support and workload.
- Game-file selection through Android's Storage Access Framework.
- Persistent SQLite library of Android document references, with migration from the earlier SharedPreferences store; source files are not copied or modified.
- Native C++ runtime connected through JNI.
- Versioned C ABI for core registration, core enumeration, and session lifecycle.
- Session state machine: created, content loaded, running, paused, stopped, and faulted.
- Host-native mock core tests for registry and session transitions.
- PSP MIPS/Allegrex integer interpreter subset linked into the Android native runtime build.
- Host-native CPU tests for arithmetic, signed operations, memory, branch delay slots, alignment, and overflow.
- Validated PBP and PARAM.SFO parsers, raw-ELF homebrew loading, and a read-only ISO9660 image reader with nested file access.
- Raw ELF32 MIPS homebrew executables can be loaded from an ISO9660 path into PSP memory; this does not add a production core or encrypted PRX support.
- Random-access block-source storage layer with memory- and file-backed adapters; the ISO9660 reader streams sectors on demand instead of requiring a fully resident image.
- GitHub Actions workflow for native tests and Android debug APK assembly.

## Current limitations

The PSP implementation remains an early subsystem and is not registered as a playable core. It now has a partial Allegrex integer interpreter, a mapped 32 MiB RAM / 2 MiB VRAM / 16 KiB scratchpad bus with KSEG aliases, and a validated ELF32 little-endian MIPS PT_LOAD loader with BSS initialization. Raw ELF executables can be loaded from ISO9660 paths or PBP DATA.PSP sections, but typical encrypted/compressed PRX payloads are not supported. Native tests execute a synthetic ELF entry point through the CPU. It still cannot boot or run PSP games. VFPU, complete Allegrex coverage, PRX decryption/relocations/imports/exports, PSP module startup and HLE services, MMIO, cache behavior, interrupts, timers, DMA, graphics, audio, UMD mounting, CSO decompression, ISO-backed PRX loading, and game compatibility remain unimplemented. The core registry is available, but no production emulator core is registered. Imported files cannot be launched.

## Console targets

| Console | Status | Direction |
|---|---|---|
| PSP | CPU interpreter foundation | First production emulator target |
| PS3 | Research / feasibility | Later |
| PS4 | Research / feasibility | Later |
| PS5 | Research only | Long-term research |

Android is first. Windows, Linux, macOS, and iOS are later platform tracks subject to separate feasibility and compatibility testing.

## Build and test

Requirements: JDK 17, Android SDK platform 36, Android NDK 27.2.12479018, CMake 3.22.1, Gradle 8.14.

Native tests:

```bash
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release
cmake --build build/native --parallel
ctest --test-dir build/native --output-on-failure
```

Android debug APK:

```bash
gradle --no-daemon :app:assembleDebug
```

APK output: `app/build/outputs/apk/debug/app-debug.apk`.

The iOS shell project and build instructions are in [`ios/`](ios/README.md).

## Product constraints

The shared application owns library, input, session, saves, settings, diagnostics, and core discovery. Each console has an independent emulator core behind a versioned interface. PSP is first; PS3 and PS4 require feasibility gates; PS5 remains research-only.

vR does not bundle games, firmware, BIOS files, encryption keys, or proprietary system software. Import only content you are legally entitled to use.

See [SPECIFICATION.md](SPECIFICATION.md), [ARCHITECTURE.md](ARCHITECTURE.md), [ROADMAP.md](ROADMAP.md), [BUILD_PLAN.md](BUILD_PLAN.md), [LICENSING.md](LICENSING.md), and the [console emulator feasibility assessment](docs/CONSOLE_EMULATOR_FEASIBILITY.md).

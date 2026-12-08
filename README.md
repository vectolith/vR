# vR

vR is a unified emulation console application. The repository contains an Android application foundation and an early native PSP CPU interpreter component. It is not yet a playable emulator.

## Implemented

- Android application module using Kotlin and Jetpack Compose.
- Dark console-style dashboard.
- Game-file selection through Android's Storage Access Framework.
- Persistent local library of document references; source files are not copied or modified.
- Native C++ runtime bootstrap connected through JNI.
- Initial versioned C ABI starting point.
- PSP MIPS/Allegrex integer interpreter subset, linked into the Android native runtime build.
- Native CMake tests for arithmetic, memory access, branch delay slots, alignment faults, and overflow.
- GitHub Actions workflow for native tests and Android debug assembly.

## Current limitations

The PSP interpreter is a CPU subsystem only. VFPU, coprocessors, full memory mapping, interrupts, timers, DMA, system services, graphics, audio, media loading, and game execution are not implemented. The runtime reports zero registered emulator cores. Imported files cannot be launched yet.

See [PSP implementation status](emulators/psp/README.md).

## Console targets

| Console | Status | Direction |
|---|---|---|
| PSP | CPU interpreter subset only | First production emulator target |
| PS3 | Not implemented | Later feasibility gate |
| PS4 | Not implemented | Later feasibility gate |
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

## Product direction

The shared application owns library, input, session, saves, settings, diagnostics, and core discovery. Each console has an independent emulator core behind a versioned interface. PSP is first; PS3 and PS4 require feasibility gates; PS5 remains research-only.

vR does not bundle games, firmware, BIOS files, encryption keys, or proprietary system software. Import only content you are legally entitled to use.

See [SPECIFICATION.md](SPECIFICATION.md), [ARCHITECTURE.md](ARCHITECTURE.md), [ROADMAP.md](ROADMAP.md), and [LICENSING.md](LICENSING.md).

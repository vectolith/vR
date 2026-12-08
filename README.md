# vR

vR is a unified emulation console application. The Android app foundation is in place; emulator cores are not yet implemented.

## Implemented foundation

- Android application module using Kotlin and Jetpack Compose.
- Console-style dashboard.
- Game-file selection through Android's Storage Access Framework.
- Persistent local library of document references. Source files are not copied or modified.
- Native C++ runtime bootstrap connected through JNI.
- Initial versioned C ABI and Android CI build workflow.

**Current runtime state:** zero registered emulator cores. Importing a game file does not mean it can be launched.

## Console targets

| Console | Status | Direction |
|---|---|---|
| PSP | Not implemented | First production core |
| PS3 | Research / feasibility | Later |
| PS4 | Research / feasibility | Later |
| PS5 | Research only | Long-term |

Android is first. Windows, Linux, macOS, and iOS are later platform tracks subject to separate feasibility and compatibility testing.

## Build

Requirements: JDK 17, Android SDK platform 36, Android NDK 27.2.12479018, CMake 3.22.1, Gradle 8.13.

```bash
gradle --no-daemon :app:assembleDebug
```

APK output: `app/build/outputs/apk/debug/app-debug.apk`.

## Product direction

The shared application owns library, input, session, saves, settings, diagnostics, and core discovery. Each console has an independent emulator core behind a versioned interface. PSP is first; PS3 and PS4 require feasibility gates; PS5 remains research-only.

vR does not bundle games, firmware, BIOS files, encryption keys, or proprietary system software. Import only content you are legally entitled to use.

See [SPECIFICATION.md](SPECIFICATION.md), [ARCHITECTURE.md](ARCHITECTURE.md), [ROADMAP.md](ROADMAP.md), and [LICENSING.md](LICENSING.md).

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
- CSO/CISO compressed disc images, decompressed on demand through the same block-source interface as ISO and PBP.
- Allegrex privileged core: COP0 Status/Cause/EPC/BadVAddr/Count, exception delivery to the general vector, ERET, and a 64 KiB vector page the kernel can install a handler into.
- Interrupt controller and SYS_TIMER with the four alarm timers, raising and clearing interrupt lines at instruction boundaries.
- HLE kernel services: thread create/start/delete/exit/delay/sleep with priority scheduling and real context switching between guest threads, semaphores, mutexes and event flags with timeouts, a first-fit user memory partition, a module load/start/stop/unload registry, system time, display frame-buffer get/set, controller polling, and a host-directory-backed virtual file system (open/close/read/write/seek/size) with path containment.
- VFPU register file and arithmetic core: the full 0x18/0x19/0x1B/0x1D arithmetic groups, the 0x34 conversion/sort/transform group (including vsbn, vwbn, vsbz, vlgb, vsrt1-4, vbfy1/2, vocp/vsocp, vsgn, vfad, vavg, vf2h/vh2f, the vc2i/vs2i/vi2c families and the vrnd random generators), the 0x3C matrix group (vmmul, vmscl, vmmov, vmidt/vmzero/vmone, vcrsp.t, vqmul.q and vrot), prefixes, constants, and MTV/MFV-style word transfers through COP2.
- Raw ELF32 MIPS homebrew executables can be loaded from an ISO9660 path into PSP memory; this does not add a production core.
- Random-access block-source storage layer with memory- and file-backed adapters; the ISO9660 reader streams sectors on demand instead of requiring a fully resident image.
- GitHub Actions workflow for native tests and Android debug APK assembly.

## Current limitations

The PSP implementation is still not a playable emulator and is not registered as a production core, but the pieces it was missing are now largely present as tested subsystems.

Working and covered by host-native tests: the Allegrex integer interpreter, the memory bus (32 MiB RAM, 2 MiB VRAM, 16 KiB scratchpad, KSEG aliases, and the exception vector page), ELF32 loading with BSS initialization, ISO9660/PBP/PARAM.SFO parsing, CSO decompression, the full graphics engine, COP0 exceptions and ERET, interrupts with the timers and IntC, the HLE kernel service table with a thread scheduler, synchronisation objects, the memory partition, the module registry and the virtual file system, and the VFPU register file and arithmetic core.

Still missing, and what keeps titles from running:

- Every decoded operation in the 0x18/0x19/0x1B/0x1D/0x34/0x3C groups executes, including the vmtvc/vmfvc control transfers, which pack the low byte of each vector lane into a 32-bit control word and back. vf2h and vh2f run full binary16 conversions with round-to-nearest-even. A prefixed vrot is modelled rather than refused: the S prefix reaches the sine lane, the cosine lane ignores every prefix, and the D prefix applies to all four lanes except cosine, replacing the S negate with the trigger's own sign bit. Anything the executor does not model is named and counted in VfpuExecutor::unimplemented() rather than writing invented register values.
- PRX import resolution by NID (51 services bound, from .lib.stub scanning or a built-in table) and PRX container loading. Relocations (R_MIPS_32/26/HI16/LO16/16/GPREL16, DT_REL and DT_RELA), image rebasing and syscall-stub installation are implemented and tested. An encrypted body is decrypted with AES-128-CBC against a key file the emulator owner supplies (VR_KIRK_KEYS, "key=" and "iv=" hex lines); no console keys are shipped. The tag-driven Kirk command layer above CBC is not modelled, and compressed bodies are not expanded, so a retail executable only loads when it is plain AES-CBC under the supplied key.
- Media engine (MPEG/H.264 decode), audio output, and UMD mounting. DMA is not in this list: the DMA controller models its registers and block transfers, is reachable through the kernel MMIO window, and is covered by its own test suite.
- The HLE table covers 51 services: threads, the clock, thread exit, display buffer, the pad peek, file open/read/write/seek/close, directory open/read/close and stat, the heap, semaphores, mutexes, event flags, message pipes, callbacks, alarms, and module load/start/stop/unload. Every one of them is reachable from an imported symbol: the loader resolves a NID against a built-in table generated from the .lib.stub names in psp_nid.cpp (45 entries, each verified against its published value in vr_psp_nid_tests) and installs a stub bound to the matching service. A NID the table does not know still gets a stub, which lands on the unimplemented path and is counted rather than guessed. A callback, and an alarm handler, run for real: the kernel queues the call and the CPU enters it at the next instruction boundary with a return frame, so the handler executes guest code and returns into the interrupted thread — vr_psp_kernel_pipe_callback_tests drives both through MipsCpu::step. The rest of the kernel — sub-interrupt handlers, VTIMERs, the module query and devctl/ioctl — is absent, so a stub bound to one of those returns unsupported and increments the counter.
- The VFS is a host directory mounted at a guest path. It does open/read/write/seek/close, directory enumeration (dopen/dread/dclose) and stat, and refuses a directory passed to open and any path containing "..". It is not a memory-stick device: there is no devctl or ioctl, no mkdir/remove/rename, and no free-space or FAT attribute reporting, so the SceIoStat fields that describe a memory stick are filled from the host file and nothing more.
- Complete Allegrex coverage beyond the integer subset that is tested.
- Cache behaviour and the full MMIO map beyond the timer block.

So: no game boots yet. Everything above is real, tested code rather than a stub, and the remaining work is the parts that need hardware keys and the large encoding/format tables.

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

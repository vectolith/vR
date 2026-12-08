# vR

**vR** is a unified, multi-platform emulation console application: one console-style interface, one game library and launcher, and independently implemented or integrated emulator cores.

**Initial platform:** Android. **Console targets:** PSP, PS3, PS4, PS5. These are project targets, not claims of current compatibility or playable support.

## Product principles

- Android-first delivery, with Windows, Linux, macOS, and iOS as separately validated platform tracks.
- One application shell and shared services; independent console-specific emulator cores.
- Hardware capability detection and evidence-based compatibility labels.
- Local-first library and save management.
- No bundling or redistribution of commercial games, proprietary firmware, or console keys.
- Auditable upstream integrations, reproducible builds, and license compliance.

## Console strategy

| System | Architecture direction | Priority |
|---|---|---|
| PSP | Allegrex/MIPS, VFPU, PSP Graphics Engine | First production core |
| PS3 | Cell PPU/SPU and RSX | Advanced feasibility and prototype |
| PS4 | AMD x86-64 and GCN-derived graphics | Advanced feasibility and prototype |
| PS5 | AMD Zen 2 and RDNA 2-derived graphics | Research-only until proven |

PS3, PS4, and PS5 emulation are substantial engineering projects. Device support is capability-dependent; Android support must not be promised without working prototypes and repeatable tests.

## Documentation

- [Product specification](SPECIFICATION.md)
- [System architecture](ARCHITECTURE.md)
- [Roadmap](ROADMAP.md)
- [Engineering build plan](BUILD_PLAN.md)
- [Licensing and content policy](LICENSING.md)
- [Compatibility and benchmark policy](COMPATIBILITY.md)
- [Architecture decision records](docs/adr/)

## Initial delivery sequence

1. Repository foundation, CI, architecture decisions, license inventory.
2. Android shell, library, controller configuration, and native runtime bridge.
3. Versioned core ABI, core registry, session lifecycle, diagnostics.
4. PSP vertical slice and measured compatibility validation.
5. PS3 and PS4 feasibility-gated development.
6. PS5 research gate.
7. Desktop and Apple platform tracks.

## Current status

This repository contains the initial product specification and engineering plan. It does not yet establish that an emulator core is implemented, that any game is compatible, or that any performance target has been met.

Users are responsible for ensuring they have the rights to use game, firmware, and other console-specific files they import. See [LICENSING.md](LICENSING.md).

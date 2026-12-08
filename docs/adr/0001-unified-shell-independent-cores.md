# ADR 0001: Unified shell with independent emulator cores

- **Status:** Accepted initial direction
- **Date:** 2026-12-08

## Context
vR targets PSP, PS3, PS4, and PS5 through one console-style application across multiple host platforms. The target systems differ substantially in CPU architecture, graphics hardware, memory model, system software, and emulation complexity.

## Decision
Build one shared application shell and service layer, with independently implemented or integrated emulator cores behind a versioned C-compatible boundary. Android is the first application target. PSP is the first production emulator target. PS3 and PS4 are later feasibility-gated tracks. PS5 remains research-only.

## Consequences
- Library, session, input, save, settings, and diagnostics services can be shared.
- Each core retains console-specific execution and graphics behavior.
- Core lifecycle, capabilities, and state formats require explicit versioning.
- Some cores will be unavailable on certain devices/platforms.
- Desktop and Apple ports require independent feasibility and UX work.
- Universal support cannot be claimed without measured evidence.

## Revisit when
A candidate core requires a materially different integration boundary; platform restrictions block a planned core; or profiling shows that the shared runtime creates unacceptable overhead.
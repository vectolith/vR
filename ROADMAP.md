# vR Roadmap

Stages are evidence-gated. A screen, stub, or successful compile does not satisfy a milestone unless its exit criteria pass.

## M0 — Foundation
- Build conventions, formatting, static analysis, CI.
- ADRs, core ABI draft, license inventory, threat model.
- Core package provenance and integrity policy.
**Exit:** reproducible baseline build, passing CI, reviewed ABI draft and legal-review process.

## M1 — Android shell
- Native Android project and navigation.
- Console-style home, library, details, settings, diagnostics.
- Storage picker/scanner, SQLite schema and migrations.
- Controller discovery and mapping UI.
**Exit:** installable on declared Android matrix; library and input workflows pass instrumentation tests.

## M2 — Runtime framework
- Core manifest/registry and ABI negotiation.
- Session state machine and native Android bridge.
- Audio/graphics/input host services and structured diagnostics.
- Mock core for lifecycle tests.
**Exit:** mock core registers, validates, launches, pauses, resumes, stops, and reports failures reliably.

## M3 — PSP vertical slice
- Complete PSP upstream license review and PPSSPP integration spike.
- Prefer a pinned PPSSPP HLE core behind the vR ABI if the license/distribution gate is approved; retain the in-house CPU subset as a test/reference subsystem.
- Implement the host adapters for content, timing, graphics, audio, input, lifecycle, saves, and diagnostics.
- Validate homebrew/test content before broader game testing.
- Save support and benchmark/compatibility harness.
**Exit:** repeatable PSP test suite passes on declared devices; no unsupported claims.

## M4 — PSP production hardening
- Expand coverage based on test evidence.
- Optimize frame pacing, thermals, audio, and controls.
- Crash recovery, save backup/migration, regression suite.
**Exit:** release candidate passes regression, privacy, security, performance, and device gates.

## M5 — PS3 feasibility
- Evaluate Cell PPU/SPU, RSX, and system requirements.
- Assess RPCS3 as the upstream candidate; prototype on supported desktop hosts only.
- Audit exact revision, per-file and third-party licenses, and host feasibility.
- Build a desktop feasibility prototype if Android is not viable.
**Exit:** repeatable prototype and platform strategy, or documented no-go/research-only decision.

## M6 — PS4 feasibility
- Evaluate x86-64 execution, graphics translation, system software, and host requirements.
- Assess shadPS4 as the upstream candidate; prototype on supported desktop hosts only.
- Measure actual boot/execution on declared hardware.
**Exit:** reproducible prototype plus legal, maintenance, and hardware review.

## M7 — PS5 research gate
- Track KytyPS5 upstream architecture, build, and compatibility evidence.
- Research public, lawful architecture information.
- Define a minimal experimental target only if technically justified.
- Evaluate dependencies, legal risks, and compute requirements.
**Exit:** evidence-based go/no-go. No production promise implied.

## M8 — Desktop track
- Windows/Linux shell and runtime integration.
- macOS shell and Metal feasibility.
- Controller, display, audio, filesystem, packaging.
**Exit:** independent platform test/release criteria pass.

## M9 — iOS shell and feasibility
- Build the native SwiftUI library and settings shell.
- Review JIT/executable-memory restrictions, file access, packaging, and store policy.
- Prototype cores that can operate within platform rules.
**Exit:** validated iOS shell, approved core strategy and working prototype; otherwise document limits.

## Cross-stage release gates
- License/provenance and SBOM.
- Threat-model review for imported content and core packages.
- Unit, integration, regression, and device tests.
- Reproducible build and pinned dependencies.
- Performance methodology and measured hardware details.
- Privacy review for network/telemetry.
- Release notes and known issues.

## Priority
Android PSP is the first product delivery path. PS3 and PS4 are advanced feasibility-gated tracks. PS5 remains research-only. Desktop and Apple ports are separate tracks and must not delay the first Android vertical slice unless needed to prove emulator feasibility.

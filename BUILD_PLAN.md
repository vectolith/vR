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
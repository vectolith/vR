# vR Compatibility and Benchmark Policy

## Compatibility labels
- **Not implemented:** no functional core path.
- **Research:** investigation/prototype only; not normal gameplay.
- **Experimental:** some execution possible; failures/regressions expected.
- **Boots:** tested title reaches a defined boot point; gameplay not implied.
- **Playable:** documented test scenario completes without a blocking defect.
- **Verified:** full documented test suite passes on stated device/core version.
- **Unsupported:** a known technical/platform limitation blocks the tested scenario.

Do not collapse these states into a generic “supported” badge.

## Device capability profile
Capture where available: CPU architecture/features/core count; RAM and memory pressure; GPU model, graphics API, driver and features; JIT/executable-memory policy; OS version/ABI; storage; thermal state; audio capabilities. Explain missing requirements. Device model alone is not a compatibility guarantee.

## Per-title test record
Record console/title identifier, region/version if known, core/version/source revision, vR version, device/OS, CPU/GPU/driver, settings, test scenario/duration, boot/playability outcome, defects, average FPS and frame-time distribution, 1% lows when sample size supports them, audio underruns, memory/thermal behavior, crashes/hangs, date, and reproducibility notes. Never publish copyrighted game files or sensitive paths.

## Benchmark methodology
- Use repeatable scenes/sequences.
- Separate cold start, loading, and steady state.
- Record warm-up and test duration.
- Measure frame-time percentiles, not only average FPS.
- Record resolution, scaling, shaders, and frame limit.
- Record thermal conditions when possible.
- Compare upstream baselines on the same hardware/settings.
- Disclose build type, compiler, and core revision.
- Do not compare unrelated devices/settings as controlled results.

## Device tiers
Do not invent arbitrary low/mid/high tiers before measurement. Define tiers from representative hardware and validated requirements. A device can support the vR shell but not a specific emulator core.

## Release policy
List tested devices and known limitations. Experimental cores are opt-in. Disable cores when required capabilities are absent. Regressions block release unless fixed or explicitly documented. Every performance claim must link to methodology and measurements.
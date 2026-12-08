# vR Licensing and Content Policy

This is an engineering policy, not legal advice. Obtain qualified legal review before distributing emulator integrations or binaries.

## Project code
Choose and document a project license before public source or binary distribution. Do not assume one permissive license can cover a repository that links copyleft or otherwise restricted components.

For every dependency or imported source file, record exact upstream project/revision, license identifier and text, copyright/attribution notices, modification history, source-distribution obligations, and compatibility with the intended distribution model.

## Candidate emulator projects
PPSSPP (PSP), RPCS3 (PS3), shadPS4 (PS4), and KytyPS5 (PS5) are candidates for evaluation, not automatic dependencies. The current feasibility assessment prefers PPSSPP as the PSP production-core candidate, subject to the unresolved project-license/distribution gate. Verify exact revision, current license, dependency licenses, platform support, redistribution rights, source obligations, trademarks, and maintenance status before adoption. Any PS5 research dependency requires the same review. Do not copy code or bundle binaries before approval.

## Firmware, keys, and games
vR must not distribute commercial game images/assets, proprietary firmware/system software, console encryption keys, or unauthorized download links/archives. Import workflows may accept user-supplied files only where lawful. Users are responsible for having the rights required in their jurisdiction. UI copy must not imply legality is universal.

## Trademarks
Console and platform names are used descriptively to identify compatibility targets and do not imply sponsorship, affiliation, or endorsement. Review product branding and store listing language. Do not use console logos in a way that implies authorization.

## Distribution controls
- Maintain an SBOM.
- Preserve all required notices.
- Publish source/build scripts when a dependency license requires it.
- Pin revisions and retain provenance.
- Re-audit licenses on dependency updates.
- Keep proprietary platform files out of source control, CI, and releases.

## Release gate
No release containing third-party emulator code/binaries until license and dependency inventory, notices, source obligations, attribution, modification records, and firmware/content exclusions are verified.
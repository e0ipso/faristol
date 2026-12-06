---
id: 2
group: "release-tooling"
dependencies: []
status: "completed"
created: 2026-12-06
skills:
  - nodejs
complexity_score: 4
execution_profile: "standard-implementation"
---
# Add the Flatpak identity to packages.mjs record, verify and SHA256SUMS

## Objective
Give `packaging/ci/packages.mjs` a fixed Flatpak identity so `record --format flatpak`, `verify` and `writeChecksums` handle the bundle through the existing code paths, without a `formats.tsv` row.

## Skills Required
Node.js (ES modules, `node:test`).

## Acceptance Criteria
- [x] `identities(version, cwd)` returns the three `formats.tsv` identities followed by `{ format: 'flatpak', version, nativeVersion: version, filename: 'faristol-<version>-x86_64.flatpak', architecture: 'x86_64', label: 'Faristol Flatpak for KDE Plasma (x86_64)' }`.
- [x] `record --format flatpak` on a file named `faristol-<version>-x86_64.flatpak` prints a record with the same fields as a native record.
- [x] `record --format nope` fails with a message naming both `packaging/formats.tsv` and the Flatpak bundle.
- [x] `verify` requires the bundle and `flatpak.json`; a missing or extra/wrong-named bundle fails; `SHA256SUMS` lists the bundle.
- [x] `npm run test:release` passes with the updated `packaging/ci/packages.test.mjs`. (The release-config test may still fail until task 3; run `node --test packaging/ci/packages.test.mjs` to judge this task.)
- [x] The module header comment describes the Flatpak identity.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Decide `nativeVersion` for the Flatpak: the plain release version (Flatpak has no native version scheme). Validate the version the same way as native formats: `formats.sh info` already rejects unpackable versions, so `identities()` fails first for bad versions; keep that order.
- Keep the Flatpak identity in one exported constant/function so the label string is defined once.

## Input Dependencies
None.

## Output Artifacts
`packages.mjs record --format flatpak --version V --file <dir>/faristol-V-x86_64.flatpak --revision R --run-id ID`, used by task 3.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Read `packaging/ci/packages.test.mjs` and extend its fixtures (it likely builds fake package files per identity) so every existing test also covers the Flatpak, plus explicit cases: missing bundle fails verify, extra unrelated `.flatpak` fails verify, `SHA256SUMS` contains the bundle line.
- Test philosophy: write a few tests, mostly integration. Test record/verify/checksum behaviour end to end on temp directories; do not unit-test trivial getters.
- Do not touch `ci.yml`, `.releaserc.json` or `release-config.test.mjs` (task 3).
</details>

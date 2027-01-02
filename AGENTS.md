# Faristol

<!-- >>> kenkeep:kk-index >>> -->
Read [.ai/kenkeep/ENTRY.md](.ai/kenkeep/ENTRY.md) first. Follow its navigation instructions to explore relevant branches, leaves and cross-links on demand.
<!-- <<< kenkeep:kk-index <<< -->

Evaluate my claims on their merits. Push back when the evidence warrants it, and explain why.

Use `PRD.md` for release requirements and `docs/design/` for interactive designs.

## Desktop

- Build and test as described in `README.md`. Use the CMake `dev` preset except on macOS, where local builds and CI use KDE Craft.
- Use the active KDE theme for colors, focus indicators, icons and sizing. On macOS, use bundled Breeze icons and the Fusion style.

## Joplin

- Access Joplin Server only as an HTTP client. Do not copy Joplin Server code.
- Use a disposable Joplin profile or a loopback fixture for integration tests. For server-source tests, use the loopback fake Joplin Server in `tests/joplinserverfixture.h`.

## CI and commits

- In `.github/workflows/ci.yml`, add every new CI job to the `needs` list of `ci-ok`, the only required check on `main`. Keep the post-merge `release` job out.
- Write Conventional Commits without co-author trailers, AI attribution or Sift ticket IDs.

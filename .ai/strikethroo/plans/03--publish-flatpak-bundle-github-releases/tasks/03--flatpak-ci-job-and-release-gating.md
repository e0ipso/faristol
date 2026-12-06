---
id: 3
group: "ci"
dependencies: [1, 2]
status: "completed"
created: 2026-12-06
skills:
  - github-actions
  - yaml
complexity_score: 6
complexity_notes: "The job, the release gating and the asset must change together: release-config.test.mjs requires release.needs to list every job, so adding the job alone breaks the tests. The container setup (privileged flathub-infra image pinned by digest) is the main uncertainty."
execution_profile: "complex-architecture"
---
# Add the flatpak CI job, gate the release on it and publish the asset

## Objective
Add a `flatpak` job to `.github/workflows/ci.yml` that builds and checks the bundle on every PR and main push and, on a release push, records and uploads it as `faristol-release-flatpak`. Make `release` need it and require its success. Add the `.flatpak` asset to `.releaserc.json`. Update `packaging/ci/release-config.test.mjs`.

## Skills Required
GitHub Actions workflow authoring, YAML/JSON configuration.

## Acceptance Criteria
- [x] `ci.yml` has a `flatpak` job: `needs: select`, same `if` behaviour as `package` (it has none; inherits success of `select`), `runs-on: ubuntu-latest`, `timeout-minutes: 150`, `permissions: contents: read`, `container` = `ghcr.io/flathub-infra/flatpak-github-actions:kde-6.11@sha256:<digest>` (tag in a comment; confirm the exact tag exists and resolve its digest with `docker buildx imagetools inspect` or `skopeo`/registry API) with `options: --privileged`.
- [x] The job checks out with `persist-credentials: false` and SHA-pinned actions, ensures the Flathub remote and `org.kde.Platform`/`org.kde.Sdk` 6.11 are installed, runs `packaging/flatpak/build.sh "$GITHUB_SHA" "$VERSION" <dir>` and the task 1 check script.
- [x] When `needs.select.outputs.publish == 'true'`: confirms `git rev-parse HEAD` equals `$GITHUB_SHA`, sets up Node 24, runs `node packaging/ci/packages.mjs record --format flatpak ...` into `<dir>/flatpak.json`, and uploads `faristol-release-flatpak` with `if-no-files-found: error`, `retention-days: 3`, `overwrite: true`. The upload directory holds only the bundle and `flatpak.json` (no build leftovers).
- [x] `release.needs` is `[test, select, package, flatpak]`; `release.if` ends with `&& needs.package.result == 'success' && needs.flatpak.result == 'success'`.
- [x] `.releaserc.json` `@semantic-release/github` assets: the three native assets, then `{ "path": "out/release/*.flatpak", "label": "Faristol Flatpak for KDE Plasma (x86_64)" }`, then `SHA256SUMS`.
- [x] `npm run test:release` and `npm run test:packaging` pass; `tools/test-check-workflows.sh` and `python3 tools/check-workflows.py` pass (run them; if the latter needs args, read the script).
- [x] Optional, if `act` or the container is available locally, not required: run the image with `--privileged` and execute the job's shell steps. Report whether it was run.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Read `tools/check-workflows.py` for rules (per-job permissions and timeout, `uses:` pinned to SHA with version comment, checkout `persist-credentials: false`). Check whether it has rules for `container.image` pinning; follow them.
- In a container job `$RUNNER_TEMP` and `$GITHUB_WORKSPACE` work; the checkout may be owned by a different UID than the container user — `build.sh` runs `git -C ... archive`, so add `git config --global --add safe.directory "$GITHUB_WORKSPACE"` if needed.
- `actions/setup-node` inside the flathub image: confirm it works in that container (glibc-based Fedora image; it should). If not, use the node already in the image or another documented approach.
- The check script needs `dbus-run-session` and `timeout`; confirm they exist in the image (inspect it locally with docker) and install via `dnf` if missing.
- Keep the comments style of the existing workflow (short comment above each job explaining it).

## Input Dependencies
- Task 1: `build.sh <commit> <version> <outdir>` and the check script path/arguments.
- Task 2: `packages.mjs record --format flatpak`.

## Output Artifacts
Updated `ci.yml`, `.releaserc.json`, `packaging/ci/release-config.test.mjs`. Task 4 documents the release asset.

## Implementation Notes
<details>
<summary>Detailed guidance</summary>

- Image: flathub-infra publishes `ghcr.io/flathub-infra/flatpak-github-actions:kde-6.11` (verify exact tag; fallback names like `kde-6.10` show the scheme). Pull it locally with docker to get the digest (`docker pull ...; docker inspect --format '{{index .RepoDigests 0}}'`) and to inspect what is installed (`flatpak list`, `which dbus-run-session node jq`).
- `jq` is used by `build.sh` (task 1); ensure it exists in the image or install it.
- Update the release-config test's asset list, the `release.if` string, and the test name ("publishes the labeled packages, the Flatpak bundle and checksums ...").
- Test philosophy: write a few tests, mostly integration; only update the existing contract tests, do not add new test files.
- Do not edit README files (task 4).
</details>

## Execution Notes
- Image: `ghcr.io/flathub-infra/flatpak-github-actions:kde-6.11` (listed in flathub-infra/actions-images), pinned to its OCI index digest `sha256:176cabd582921c60bcfe1362f870017000f2556162b66bf33ddc1071c4693a85` (`docker buildx imagetools inspect`). The image is Freedesktop SDK 26.08, not Fedora: it has no dnf, but it has git, jq, dbus-run-session, timeout, flatpak 1.18.1, flatpak-builder 1.4.12, and org.kde.Platform and org.kde.Sdk 6.11 in the system installation.
- The bundle goes to `out/flatpak` in the checkout. In a container job, `${{ runner.temp }}` is the host path, not the container path.
- `check-bundle.sh` changed for the CI image. Flatpak 1.18 stores `--socket=fallback-x11` as `fallback-x11` only. Flatpak 1.16 stores it as `x11` and `fallback-x11`. The check now folds both forms the same way.
- The job's `run:` steps passed in the pinned image with `docker run --privileged` (rootless Docker), with VERSION=0.2.0 and the publish steps included.

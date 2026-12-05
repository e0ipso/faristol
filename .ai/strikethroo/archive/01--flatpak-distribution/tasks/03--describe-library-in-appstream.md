---
id: 3
group: "flatpak-distribution"
dependencies: []
status: "completed"
created: 2026-12-05
skills:
  - appstream
complexity_score: 3
execution_profile: "docs-and-config"
---
# Describe Folio in AppStream

## Objective

Describe the local library workflow and show it with existing screenshots.

## Skills Required

appstream

## Acceptance Criteria

- [x] appstreamcli validate exits zero on the generated or installed metainfo.
- [x] The default screenshot and any additional screenshot load from stable public image URLs and show the local library workflow.

## Technical Requirements

Use the existing metainfo source and CMake release metadata generation.

## Input Dependencies

The current AppStream source and representative screenshots already published by the repository.

## Output Artifacts

Updated data/com.canpicasoft.joplin-folio.metainfo.xml.

## Implementation Notes

<details>
<summary>Implementation and verification</summary>

Identify public PNG URLs pinned to a commit that already contains the screenshots. Describe browsing, full-text search, editing and attachments from a folder selected by the user. Present Web Clipper as an optional connection. Keep the application ID, licensing and release metadata fields intact. Configure the dev preset and validate the generated XML.

</details>

## Verification

`cmake --preset dev -B build/appstream-dev` configured and generated the
metainfo with release version `0.1.0` and date `2026-12-05`. Configure used
the workspace's local Qt HttpServer and WebSockets SDK through
`QT_ADDITIONAL_PACKAGES_PREFIX_PATH` and `LD_LIBRARY_PATH`, and explicit
`OPENSSL_INCLUDE_DIR` and `OPENSSL_CRYPTO_LIBRARY` paths.

`appstreamcli validate build/appstream-dev/data/com.canpicasoft.joplin-folio.metainfo.xml`
exited zero and printed `✔ Validation was successful.`

`curl --fail --silent --show-error --location` fetched both pinned URLs with
HTTP 200 and content type `image/png`. `cmp` confirmed both downloads match
the repository screenshots. The default `studio-editor.png` (88,017 bytes)
shows the Markdown editor with the Sync folder status. `first-run.png`
(36,963 bytes) shows the Choose sync folder button.

## Noteworthy Events

- [2026-12-05] The initial isolated configure could not find Qt HttpServer or
  OpenSSL Crypto using system defaults. Configure succeeded with paths from
  the workspace's local SDK and emitted QML import target warnings.
- [2026-12-05] The task changes static XML, so the generated metadata validator
  and direct image downloads cover the acceptance criteria.

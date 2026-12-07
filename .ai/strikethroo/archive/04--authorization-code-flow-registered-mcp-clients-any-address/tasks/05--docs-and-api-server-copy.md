---
id: 5
group: "documentation"
dependencies: [2]
status: "completed"
created: 2026-12-07
skills:
  - technical-writing
  - qml-kirigami
complexity_score: 3
---
# Update API docs and API Server page copy for the registered-client authorization code flow

## Objective
Describe the new flow, its scope rule, the approval prompt, the TLS trust requirement and the known MCP revision-gate limitation in the docs, and fix the API Server page copy and its test.

## Skills Required
Technical writing (`technical-writing`) and QML string/test edits (`qml-kirigami`).

## Acceptance Criteria
- [ ] `src/ApiServerPage.qml`: the non-loopback access text no longer says "Approval prompts work only on a loopback address." It says registered clients with a notebook grant can sign in on this address with approval in this window, or with client_credentials. The code comment above it is corrected. `tests/tst_configure.qml` asserts the new text.
- [ ] `docs/api/README.md`: token overview, "Approve flow on loopback" and "Registered clients on any address" sections, discovery field list (both listener kinds), token endpoint behaviour (`/mcp/oauth/token` accepts `authorization_code` with `client_secret_basic` or, on loopback, the public client; and `client_credentials`), redirect URI rule (loopback callbacks, `localhost`, any port), scope rule and its difference from client_credentials, and the error table.
- [ ] `docs/api/connect-mcp.md`: replace the statement that many desktop MCP clients cannot connect with steps to add a registered client (client ID and secret) to an authorization-code MCP client (e.g. Claude Code), the approval prompt, the scope rule, trusting the exported certificate in both the browser and the MCP client (e.g. `NODE_EXTRA_CA_CERTS`), and the `-32020` revision gate as a known limitation needing a follow-up.
- [ ] `docs/api/connection-setup.md` and root `README.md`: correct "cannot use the Approve flow" wording for registered clients.
- [ ] `docs/api/openapi.yaml` unchanged.
- [ ] Prose follows unslop / plain-English style; no marketing tone.
- [ ] Verification: `ctest --preset dev -R 'faristol.configure' --output-on-failure` exits 0; `grep -rn "Approval prompts work only on a loopback" src tests docs README.md` returns nothing; qmllint on `src/ApiServerPage.qml` and `tests/tst_configure.qml` shows no new warnings.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/ApiServerPage.qml`, `tests/tst_configure.qml`, `docs/api/README.md`, `docs/api/connect-mcp.md`, `docs/api/connection-setup.md`, `README.md`.
- Facts must match the implementation from task 2 (endpoint paths, metadata fields, error codes, rate limits, 2-minute code and 15-minute token lifetimes, 90-second consent timeout).

## Input Dependencies
Task 2 (behaviour to document). Task 3 for the prompt contents (soft).

## Output Artifacts
Updated docs and UI copy.

## Implementation Notes
<details>
<summary>Guidance</summary>

- Read the plan's "UI Copy and Documentation" section for the full list.
- Read the current text first: `grep -n -i "approve\|loopback\|client_credentials\|authorization code" docs/api/*.md README.md`.
- Keep the `access` property logic in `ApiServerPage.qml` (empty on loopback); only the string changes. `tests/tst_configure.qml` around line 440 compares the full string.
- `faristol.configure` runs `tst_configure.qml` under the connected test runner; it may need the headless Wayland env from `t3.service` (`WAYLAND_DISPLAY=wayland-headless`).
</details>

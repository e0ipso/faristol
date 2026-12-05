---
id: 6
group: "flatpak-distribution"
dependencies: [4]
status: "completed"
created: 2026-12-05
skills:
  - https-testing
  - mcp-protocol
complexity_score: 6
complexity_notes: HTTPS and MCP share one listener and client state across restarts. Web Clipper checks the opposite direction using the same network permission.
execution_profile: "complex-architecture"
---
# Verify installed loopback connections

## Objective

Verify both directions of the standard Flatpak network grant with Folio’s existing authorizations.

## Skills Required

https-testing, mcp-protocol

## Acceptance Criteria

- [x] The installed app reads a host Web Clipper loopback fixture. The fresh HTTPS listener is stopped and defaults to loopback.
- [x] A host client uses the connection export to verify the certificate and read an approved notebook. MCP reads are limited to the consented notebook scope after in-app consent.
- [x] Disabling MCP keeps HTTPS working. Stopping the listener closes both access paths. Restart preserves the expected certificate and client registration.

## Technical Requirements

Use a disposable app profile and loopback fixtures, and keep the existing TLS and OAuth behavior. Add a peer check only if a LAN or tailnet setup is available.

## Input Dependencies

The installed bundle from task 4 and the existing API setup guide and smoke tests.

## Output Artifacts

Repeatable observations of Clipper, verified TLS, approval, scope, and listener lifecycle.

## Implementation Notes

<details>
<summary>Implementation and verification</summary>

Use an isolated session and fixture distinct from the portal test. Verify the default before modifying settings. Start Folio’s listener, register only a disposable client and use its real connection export. Run signed-in scoped requests, then exercise the in-app MCP opt-in and approval and service transitions. Compare the certificate fingerprint and test persisted registration after restart.
Apply these test rules. Write tests for custom business logic and algorithms, critical user workflows and data transformations, edge cases and error conditions in core functionality, integration points, and complex validation or calculation logic. Omit tests for third-party framework functionality, simple CRUD without custom logic, trivial getters and setters, static configuration, and obvious functionality that fails immediately. Combine related scenarios into one task and favor integration and critical-path coverage over per-method coverage.

</details>

## Installed verification

Folio 0.1.0 from task 4 ran as a clean user Flatpak installation in the
disposable Debian 13.8 guest's dedicated network test account. The installed
app commit was `d0d5366b39c71147a7b8c8fdaef346692163d6c317fd1caa22c9f72e5fde1bc7`.
The guest's bundle SHA-256 matched task 4. The test used the package's
`shared=network;ipc;` grant. The system and user override lists were empty
for this app.

| Check | Observation |
|---|---|
| Fresh start | The API status read **API server stopped**, **Listen address** selected `127.0.0.1`, MCP was off and TCP port 8443 refused connections. |
| Host Web Clipper | Folio authenticated to the read-only fixture at `127.0.0.1:32829`. The fixture logged `GET /ping`, `GET /folders` and `GET /notes`. Folio displayed the fixture's Work and Digital Setup notebooks. |
| Connection export | KDE received `org.freedesktop.portal.FileChooser.SaveFile` twice, once on each app launch, and Folio wrote the HTTPS origin and public PEM certificate to the selected host file. A host Python client trusted only that certificate and verified `https://127.0.0.1:8443` over TLS 1.3. The same certificate failed verification for a different hostname. |
| REST scope | A client registered for Digital Setup obtained a `library:read` token. It listed only Digital Setup and read the full Keyboard shortcuts note. A direct request for the Work note Project handoff returned HTTP 404. |
| MCP scope | The MCP endpoint challenged unauthenticated requests and the REST token with HTTP 401. The OAuth authorization request waited for in-app consent. After selecting Work and choosing **Allow read access**, the host completed the S256 PKCE exchange. The client listed only Work, read Project handoff in its Bravo subnotebook, received a tool error on a direct read of Keyboard shortcuts, and found no results for that note's title. |
| Disable and stop | Disabling MCP returned HTTP 404 for the approved MCP token. The existing REST token still returned HTTP 200. Re-enabling MCP rejected the former MCP token with HTTP 401 and required fresh consent. Stopping the listener then caused both the REST and MCP requests to fail with TCP connection refusal. |
| Full app restart | Folio opened with its listener stopped. After reconnecting to Clipper, selecting that library and starting the listener, old REST and MCP tokens returned HTTP 401. The original REST client credentials obtained a fresh `library:read` token with the same scope. The two exports matched byte for byte and verified the same peer certificate, SHA-256 `73e2e2e0ee018059a4d4517a513f5f1cb7f05c06857b71271f372892aa060927`. Folio closed and released the port. |

The VM used QEMU user-mode networking with an SSH forward. A separate LAN
or tailnet peer was unavailable.

## Repeat the check

The verification runner and evidence are in `out/flatpak-qa/network/`.
The runner uses AT-SPI and X11 input to drive the installed Folio UI, watches
the FileChooser call with `dbus-monitor`, and sends HTTPS requests from a host
process with Python's standard library. The fixture wrapper uses the existing
design-capture library and attachment files, maps the sample IDs to Joplin's
32-character IDs and implements the authenticated single-folder lookup Folio
uses to verify notebook ancestry. The session runner keeps the same disposable
Flatpak profile for both launches. Client secrets and tokens stay in the
driver's memory.

Run on the dedicated guest account with a fresh Folio profile and port
8443 available. Copy `run-network.sh`, `check-network.py` and
`clipper-fixture.py` from the evidence directory into `~/network-qa`.

```sh
pin=42f6313472cc79fb183f4a7cc65962283c029bf9
flatpak install --user --noninteractive --bundle "/opt/folio-test/joplin-folio-$pin-x86_64.flatpak"
bash ~/network-qa/run-network.sh ~/network-qa
```

The full run exited 0 with 21 passing observations. `verification.log`
contains those observations. `save-portal.profile` contains both
FileChooser calls, and `clipper.log` records methods and paths with query
strings omitted. This task exercised the installed package's existing
behavior and required no production changes.

## Final candidate

All 21 observations also passed after installing final OSTree commit
`edf292683ca8c04bd3c99f8b2bcdf2ba3c3360b91419a41a46d2cc422b3bf8fd`
with a fresh disposable profile. The host verified the TLS 1.3 connection
and the same certificate before and after the full app restart. See
`out/flatpak-qa/final-network.log`.

## Noteworthy events

- 2026-12-05. The stock design-capture fixture serves folder collections.
  The scoped API verification also needed `/folders/<id>` to check ancestors.
  The runner supplied that read in its loopback fixture wrapper.
- 2026-12-05. The headless guest lacked KGlobalAccel, so Alt+F4 did not quit Folio during an initial restart attempt. The verification runner sent the X11 window-manager close request and checked that both Folio processes exited cleanly.

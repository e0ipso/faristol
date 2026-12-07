---
id: 3
group: "desktop-consent"
dependencies: [2]
status: "completed"
created: 2026-12-07
skills:
  - cpp-qt
  - qml-kirigami
complexity_score: 5
---
# Show a registered-client consent prompt in the desktop window

## Objective
Let the owner approve or deny a registered client's authorization request in the Faristol window, seeing the registration name, client ID, stored notebook grant, write access and the requesting peer address.

## Skills Required
Qt C++ QObject properties (`cpp-qt`) and QML / Kirigami dialogs (`qml-kirigami`).

## Acceptance Criteria
- [ ] `FaristolApiHost::requestMcpConsent` takes the consent request description from task 2 and stores it while the consent is pending. QML can read, through properties with `mcpConsentChanged` notification: whether the pending request is from a registered client, the client name, the client ID, the notebook name (or "whole library") for the stored grant, the notes/notebooks write flags, and the peer address string.
- [ ] A new `Q_INVOKABLE` approves or denies a registered-client consent without a notebook choice. Approving resolves the promise with the stored grant from the registry at that moment; denying resolves with `std::nullopt`. The public-client `resolveMcpConsent(notebookId)` path is unchanged.
- [ ] The single pending consent, the 90-second timer, the "no library selected" refusal and `finishMcpConsent` cleanup are unchanged and also clear the new request properties.
- [ ] `src/Main.qml` `mcpConsentDialog` (or a sibling dialog) shows, in registered-client mode, the name, client ID, notebook scope, granted write access and peer address with Approve and Deny buttons, using existing theme-bound components. Public-client mode looks and behaves as before. Strings use `qsTr`.
- [ ] Verification: `cmake --build --preset dev --parallel` succeeds; `ctest --preset dev -R 'faristol.headless-api-server'` still passes for `desktopMcpLifecycle`; qmllint on `src/Main.qml` reports no new warnings (use the project's qmllint target or the qmllint step in `packaging/ci/check.sh`).

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/FaristolApiHost.h`, `src/FaristolApiHost.cpp`, `src/Main.qml`.
- Keep UI colors, focus indicators, icons and sizing tied to the active KDE theme (AGENTS.md).
- Notebook name lookup: reuse whatever `FaristolApiHost` / `m_library` already uses to list notebooks for the grant UI; the root `""` means the whole library.

## Input Dependencies
Task 2: the consent request description type and the updated `Consent` callback signature.

## Output Artifacts
QML-visible consent properties and an invokable that task 4's `desktopMcpLifecycle` registered-client test drives.

## Implementation Notes
<details>
<summary>Guidance</summary>

- Read `.ai/kenkeep/ENTRY.md`, then the `qml-ui` and `qml-testing` branches for dialog conventions (accessible names, focusable help text, accelerator naming).
- Existing pieces: `FaristolApiHost.cpp` around lines 170-280 (`requestMcpConsent`, `resolveMcpConsent`, `finishMcpConsent`, `m_mcpConsentTimer`), `Main.qml` around line 5800 (`mcpConsent` dialog, `objectName: "mcpConsentDialog"`, `mcpNotebook` combo, `onAccepted` / `onRejected`).
- Suggested API: `Q_PROPERTY(QVariantMap mcpConsentRequest READ ... NOTIFY mcpConsentChanged)` with keys `registered`, `name`, `clientId`, `notebook`, `notesWrite`, `notebooksWrite`, `peer`; plus `Q_INVOKABLE void resolveRegisteredMcpConsent(bool approve)`. Keep names consistent with existing members.
- When approving a registered client, re-read the grant through `FaristolServer::clientCredentials()` lookup from task 1 so a grant edited while the prompt was open is used; if it is gone, resolve with `std::nullopt`.
- Peer address: display `QHostAddress::toString()`; strip the IPv4-mapped prefix for readability if trivial.
- Hide the notebook combo in registered mode; show read-only labels instead. Give the dialog an accessible description that includes the client name and peer.
</details>

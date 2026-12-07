---
id: 4
group: "ui"
dependencies: [2]
status: "completed"
created: 2026-12-06
skills:
  - qml-kirigami
  - qt-cpp
complexity_score: 5
---
# Explain MCP access per address type on the API Server page

## Objective
Expose whether the listener address is loopback from `FaristolApiHost` and update the MCP card in `src/ApiServerPage.qml` so it states which clients can connect on the current address type. Update `tests/tst_configure.qml`.

## Skills Required
QML/Kirigami (KDE theme and accessibility rules) and a small Qt C++ property.

## Acceptance Criteria
- [x] `FaristolApiHost` has a read-only `Q_PROPERTY(bool listeningOnLoopback ...)` (notify with the existing status signal) that is true when the configured or bound address is loopback.
- [x] MCP card (`objectName` `apiMcpStatus` and the other existing objectNames kept):
  - MCP available on loopback: the current "MCP endpoint available" status, unchanged.
  - MCP available on non-loopback: an available status plus a short description: only registered clients with a notebook grant can connect; the approval prompt works only on a loopback address.
  - MCP on but unavailable (listener stopped or no library): hint no longer mentions loopback (for example "Start the API server with a library selected.").
  - MCP off: the blurb mentions both approved local clients and registered clients.
- [x] Strings are short (they are spoken through `Accessible.StatusBar` and `Announcer`), translatable with `qsTr`, and use only theme colors and Kirigami/QQC2 controls (AGENTS.md).
- [x] `tests/tst_configure.qml` (~185-226) asserts the changed strings, and a non-loopback case if the harness can set the property (check how the harness fakes `FaristolApiHost`; if it is a real host, add the case only if a non-loopback address can be configured without binding).
- [x] `cmake --build --preset dev --target all_qmllint`, `qmllint tests/*.qml` and `ctest --preset dev -R faristol.configure` pass in the `faristol-ci` image.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- Files: `src/FaristolApiHost.h/.cpp`, `src/ApiServerPage.qml` (~202-254, status at ~224-228), `tests/tst_configure.qml`.
- Read `.ai/kenkeep/nodes/accessibility/index.md` and `.ai/kenkeep/nodes/qml-testing/index.md` before editing.

## Input Dependencies
Task 2 (`mcpUrl()` non-empty on non-loopback when enabled).

## Output Artifacts
Updated page and QML tests (plan success criterion 5).

## Implementation Notes
<details>

1. Find the address source: the host stores listener settings (`m_server` settings or a preference). Use `QHostAddress(...).isLoopback()` on the configured address so the property is right even before start.
2. Keep the existing `Announcer` wiring; only change the text bindings.
3. Suggested strings (keep or shorten):
   - available, non-loopback description: "Only registered clients with a notebook grant can connect here. Approval prompts work only on a loopback address."
   - unavailable hint: "Start the API server with a library selected."
   - off blurb: "Lets approved local clients and registered clients read the selected library over MCP."
4. Run in Docker from the worktree root:
   ```sh
   docker run --rm --cap-drop DAC_OVERRIDE --cap-drop DAC_READ_SEARCH --cap-drop FOWNER \
     -v "$PWD:$PWD" -w "$PWD" faristol-ci bash -c 'cmake --preset dev && cmake --build --preset dev -j"$(nproc)" && cmake --build --preset dev --target all_qmllint && /usr/lib/qt6/bin/qmllint tests/*.qml && ctest --preset dev -R configure'
   ```
5. Commit as `feat(ui): ...` without trailers.
</details>

---
type: practice
title: Wait one frame before focusing an InlineMessage action button
description: >-
  Kirigami InlineMessage places its action buttons (ActionToolBar) on the next
  frame; focus them after frameSwapped.
tags:
  - qml
  - kde
  - kirigami
  - focus
  - accessibility
kk_schema_version: 3
kk_id: practice-wait-a-frame-before-focusing-an-inlinemessage-action
kk_derived_from: []
kk_relates_to:
  - practice-keep-the-import-wizard-a-qt-quick-controls-dialog
kk_depends_on: []
kk_confidence: medium
---
A Kirigami `InlineMessage` shows its `actions` in an internal `ActionToolBar`, which places the buttons when the window draws the next frame. Right after the message becomes visible, no visible button for the action exists yet, so `forceActiveFocus()` has nothing to focus.

`focusFileProblem()` in `src/ImportWizard.qml` shows the pattern: find the visible child whose `action` is the wanted action (`actionButton()`); if none shows yet, connect once to the window's `frameSwapped` and try again after that frame.

Keep `searchLoadMessage.actions` empty while Faristol shows the title-only search status. Kirigami's toolbar can affect the wrapped message's layout even when the action is hidden. Include Retry only when `win.searchState === "failed"`.

<!-- kk:related:start -->
# Related

- Related: [practice-keep-the-import-wizard-a-qt-quick-controls-dialog](practice-keep-the-import-wizard-a-qt-quick-controls-dialog.md)
<!-- kk:related:end -->

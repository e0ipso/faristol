---
type: practice
title: Keep the import wizard a Qt Quick Controls Dialog
description: >-
  FormCardDialog and Kirigami.Dialog drop the title-bar close button that JOPL-0167 relies on.
tags:
  - qml
  - kde
  - dialog
  - import
kk_schema_version: 3
kk_id: practice-keep-the-import-wizard-a-qt-quick-controls-dialog
kk_derived_from: []
kk_relates_to:
  - practice-name-accelerator-buttons-for-accessibility
kk_depends_on: []
kk_confidence: high
---
`src/ImportWizard.qml` is a QQC2 `Dialog` (`C.Dialog`), not a kirigami-addons `FormCardDialog` or a `Kirigami.Dialog`. Those two replace the dialog header with their own heading (`FormCardDialog` sets `header: Kirigami.Heading`), so the desktop style's title bar and its close button go away.

The wizard needs that close button: during a save the close button, Escape and Cancel do nothing, so the window can finish the note (JOPL-0167). Keep `C.Dialog` and draw the KDE assistant parts (heading, page indicator, footer) inside it.

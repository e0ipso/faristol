---
type: practice
title: Give buttons with & accelerators an explicit accessible name
description: >-
  Qt Quick gives a button with & marks an empty accessible name; set Accessible.name without them.
tags:
  - qml
  - accessibility
  - orca
  - shortcuts
kk_schema_version: 3
kk_id: practice-name-accelerator-buttons-for-accessibility
kk_derived_from: []
kk_relates_to:
  - practice-keep-the-import-wizard-a-qt-quick-controls-dialog
kk_depends_on: []
kk_confidence: high
---
Qt Quick exposes a button whose `text` holds `&` accelerator marks (for example `qsTr("&Next")`) with an empty accessible name, so Orca and AT-SPI see a button with no name.

Set `Accessible.name` explicitly on such a button, with the marks removed. `src/ImportWizard.qml` does this with `withoutMnemonic(text)`, which removes a single `&` and turns `&&` into `&`. `tests/tst_import.qml` checks the names of the wizard buttons.

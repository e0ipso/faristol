---
type: practice
title: Give & accelerator buttons an accessible name; mark them only while enabled
description: >-
  Qt Quick gives a button with & marks an empty accessible name and keeps the enabled state its accelerator had at registration.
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

A Qt Quick button registers its `&` accelerator with the enabled state that the button has at that moment and never updates it, so an accelerator registered while the button was disabled never works (JOPL-0198). Give the text the `&` mark only while the button is enabled; each change of the text registers the accelerator again. `src/ImportWizard.qml` does this with `accelerated(text, enabled)`.

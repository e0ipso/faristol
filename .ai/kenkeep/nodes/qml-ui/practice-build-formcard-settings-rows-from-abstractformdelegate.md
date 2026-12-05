---
type: practice
title: Build FormCard settings rows from AbstractFormDelegate with real controls
description: >-
  Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls.
tags:
  - qml
  - kde
  - formcard
  - accessibility
  - settings
kk_schema_version: 3
kk_id: practice-build-formcard-settings-rows-from-abstractformdelegate
kk_derived_from: []
kk_relates_to:
  - practice-store-typed-spinbox-values-when-editing-finishes
kk_depends_on: []
kk_confidence: high
---
Configure Faristol (`src/ConfigurePage.qml`) is a kirigami-addons FormCard page. Its rows use the local `Setting` component, a `FormCard.AbstractFormDelegate` that shows the setting name and a one-sentence description and holds a real QQC2 control (`C.SpinBox`, `C.ComboBox` and so on) in its `control` slot.

Do not replace these rows with the stock `FormSpinBoxDelegate` or `FormComboBoxDelegate`. Those delegates do not give their inner control an `Accessible.name`, so Orca reads the focused spin box or combo box without a name.

The `Setting` row takes no focus and sets `Accessible.ignored: true`. Each control sets its own `Accessible.name`, and its `Accessible.description` when it has a status message.

<!-- kk:related:start -->
# Related

- Related: [practice-store-typed-spinbox-values-when-editing-finishes](practice-store-typed-spinbox-values-when-editing-finishes.md)
<!-- kk:related:end -->

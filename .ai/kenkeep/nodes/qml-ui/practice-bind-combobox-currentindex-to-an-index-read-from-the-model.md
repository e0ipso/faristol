---
type: practice
title: Bind ComboBox currentIndex to an index read from the model
description: >-
  indexOfValue() does not notify when the model loads; compute the index from
  the model and restore the binding after activated.
tags:
  - qml
  - combobox
  - settings
  - bindings
kk_schema_version: 3
kk_id: practice-bind-combobox-currentindex-to-an-index-read-from-the-model
kk_derived_from: []
kk_relates_to:
  - practice-read-and-write-faristol-settings-explicitly
kk_depends_on: []
kk_confidence: high
---
A QML `ComboBox` binding such as `currentIndex: indexOfValue(stored)` is not evaluated again when the model loads, because `indexOfValue()` sends no change notification. The box then shows the first entry instead of the stored value.

Compute the index from the model in a property, for example `model.findIndex(entry => entry.value === chosen)`, and bind `currentIndex` to that property. When the user picks an entry, the assignment replaces the binding. Restore it in `onActivated` with `currentIndex = Qt.binding(...)`, so a later change to the stored value (for example Restore defaults) still updates the box. The `Choice` component in `src/ConfigurePage.qml` does this.

<!-- kk:related:start -->
# Related

- Related: [practice-read-and-write-faristol-settings-explicitly](practice-read-and-write-faristol-settings-explicitly.md)
<!-- kk:related:end -->

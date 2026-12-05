---
type: practice
title: Store a typed SpinBox value when editing finishes
description: >-
  The KDE desktop SpinBox applies each typed prefix as its value; store typed values on editingFinished.
tags:
  - qml
  - kde
  - spinbox
  - settings
kk_schema_version: 3
kk_id: practice-store-typed-spinbox-values-when-editing-finishes
kk_derived_from: []
kk_relates_to:
  - practice-read-and-write-faristol-settings-explicitly
kk_depends_on: []
kk_confidence: high
---
In the `org.kde.desktop` style, an editable QQC2 `SpinBox` sets its value from each valid prefix that the user types, and emits `valueModified` for each one. Typing 41185 into the Web Clipper port stored 4, 41, 411 and 4118 first.

The order of signals tells a typed value from a step. For typed input the spin box emits `valueModified` before its `contentItem` (a `TextInput`) emits `textChanged`. For the arrow keys and the spin buttons, the text changes first.

The port spin box in `src/ConfigurePage.qml` uses this order. It keeps the last reported text in `shownText` and stores a modified value at once only when `shownText` already shows it (a step). A typed value is stored by `commitPort()`, which runs on the `TextInput`'s `editingFinished` (Return or focus loss) and when Configure Faristol closes (`onAboutToHide` in `src/Main.qml`). Use the same pattern for other editable spin boxes whose value has side effects.

<!-- kk:related:start -->
# Related

- Related: [practice-read-and-write-faristol-settings-explicitly](practice-read-and-write-faristol-settings-explicitly.md)
<!-- kk:related:end -->

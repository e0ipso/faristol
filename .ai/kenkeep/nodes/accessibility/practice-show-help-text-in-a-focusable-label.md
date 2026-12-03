---
type: practice
title: 'Show help text in a focusable Label, not a TextEdit'
description: >-
  A TextEdit ignores the theme control font; help text uses a Label with
  activeFocusOnTab so keyboard and Orca users can reach it.
tags:
  - qml
  - accessibility
  - fonts
  - kde
kk_schema_version: 3
kk_id: practice-show-help-text-in-a-focusable-label
kk_derived_from: []
kk_relates_to:
  - map-announcer-speaks-status-text-that-stays-shown
kk_depends_on: []
kk_confidence: high
---
A `TextEdit` does not use the font of the Qt Quick Controls style, so text in it does not match the KDE theme fonts. Do not use a read-only `TextEdit` only to make help text reach keyboard focus.

Use a `Label` from QtQuick.Controls with `activeFocusOnTab: true`, `Accessible.role: Accessible.StaticText` and `Accessible.name: text`. Set the font from the theme, for example `K.Theme.smallFont`. The `firstRunHelp` label in `src/FirstRunPage.qml` is the reference.

<!-- kk:related:start -->
# Related

- Related: [map-announcer-speaks-status-text-that-stays-shown](map-announcer-speaks-status-text-that-stays-shown.md)
<!-- kk:related:end -->

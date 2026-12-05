---
type: practice
title: Seed the window size in settings before a test opens Main
description: >-
  Main restores the stored or default size on start, so a size given at
  creation reverts unless the settings hold both width and height.
tags:
  - testing
  - qml
  - window
  - settings
kk_schema_version: 3
kk_id: practice-seed-window-size-in-settings-before-opening-main
kk_derived_from: []
kk_relates_to:
  - practice-read-and-write-faristol-settings-explicitly
  - map-qml-tests-run-on-the-offscreen-platform
kk_depends_on: []
kk_confidence: high
---
`Main.qml` calls `restoreWindowState()` in `Component.onCompleted`. When the `Window/width` or `Window/height` setting is missing or invalid, it sets both to the defaults (1240 x 812). When both are valid, it clamps each one between the window minimum and the screen size. The offscreen test screen is 800 x 800 px, so a stored size above 800 px becomes 800. A width or height passed to `createObject` is replaced.

A test that needs a specific width writes both `Window/width` and `Window/height` to the disposable settings first (`fixture.setSetting(...)`), with values that fit in 800 x 800 px. Then it opens the window and asserts `win.width` and `win.height`. A height set on `win` after `openWindow()` returns is kept, because the restore has already run. `openSizedWindow` in `tests/tst_notebook_navigation.qml` is the reference helper: it stores both values when a width is given, and otherwise sets only the height after it opens the window.

<!-- kk:related:start -->
# Related

- Related: [practice-read-and-write-faristol-settings-explicitly](../qml-ui/practice-read-and-write-faristol-settings-explicitly.md)
- Related: [map-qml-tests-run-on-the-offscreen-platform](map-qml-tests-run-on-the-offscreen-platform.md)
<!-- kk:related:end -->

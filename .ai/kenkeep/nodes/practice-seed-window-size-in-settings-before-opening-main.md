---
type: practice
title: Seed the window size in settings before a test opens Main
description: >-
  Main restores the stored or default size on start, so a width given at
  creation reverts to 1240 px unless the settings hold it.
tags:
  - testing
  - qml
  - window
  - settings
kk_schema_version: 3
kk_id: practice-seed-window-size-in-settings-before-opening-main
kk_derived_from: []
kk_relates_to:
  - practice-read-and-write-folio-settings-explicitly
kk_depends_on: []
kk_confidence: high
---
`Main.qml` calls `restoreWindowState()` in `Component.onCompleted`. It sets the width and height from the `Window/width` and `Window/height` settings, or to the defaults (1240 x 812) when those settings are missing or invalid. A width or height passed to `createObject`, or set just after creation, is replaced.

A test that needs a specific window size writes it to the disposable settings first (`fixture.setSetting("Window/width", ...)`), then opens the window and asserts `win.width` and `win.height`. `openSizedWindow` in `tests/tst_notebook_navigation.qml` is the reference helper.

<!-- kk:related:start -->
# Related

- Related: [practice-read-and-write-folio-settings-explicitly](practice-read-and-write-folio-settings-explicitly.md)
<!-- kk:related:end -->

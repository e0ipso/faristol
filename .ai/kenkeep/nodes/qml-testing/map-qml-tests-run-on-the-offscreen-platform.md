---
type: map
title: QML tests run on Qt's offscreen platform
description: >-
  ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen,
  and StandardKey.Preferences is not KDE's Configure key.
tags:
  - testing
  - qml
  - offscreen
  - window
  - shortcuts
kk_schema_version: 3
kk_id: map-qml-tests-run-on-the-offscreen-platform
kk_derived_from: []
kk_relates_to:
  - practice-seed-window-size-in-settings-before-opening-main
kk_depends_on: []
kk_confidence: high
---
`tests/CMakeLists.txt` sets `QT_QPA_PLATFORM=offscreen` and `QT_QUICK_BACKEND=software` for the test executables. The offscreen platform is different from a KDE session:

- The screen is 800 x 800 px (`Screen.desktopAvailableWidth` and `desktopAvailableHeight` are 800). `restoreWindowState()` in `src/Main.qml` clamps a stored window size to the screen, so a test that stores a larger size gets 800 px.
- `StandardKey.Preferences` gives the single Settings key, not KDE's Configure shortcut (Ctrl+Shift+,). This is why `configureShortcut` in `src/Main.qml` uses the literal sequence `"Ctrl+Shift+,"`. Do not use a `StandardKey` value when the shortcut must match KDE on every platform theme.

To run one test file or function by hand, run `faristol-qml-tests` or `faristol-connected-tests` directly with `-input` and set the same `ENVIRONMENT` values that `tests/CMakeLists.txt` gives that test. Without `QT_QPA_PLATFORM=offscreen` the binary opens on the current graphical session, which has another screen size and theme, so results differ from ctest.

<!-- kk:related:start -->
# Related

- Related: [practice-seed-window-size-in-settings-before-opening-main](practice-seed-window-size-in-settings-before-opening-main.md)
<!-- kk:related:end -->

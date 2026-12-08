---
type: practice
title: QApplication quit does not close the QML main window
description: >-
  QApplication's Quit closes only widgets, so Main's onClosing guards never run;
  DesktopShell closes the window first (issue #40).
tags:
  - qt6
  - qml
  - quit
  - close
  - macos
kk_schema_version: 3
kk_id: practice-qapplication-quit-skips-qquickwindow-close-guards
kk_derived_from: []
kk_relates_to: []
kk_depends_on: []
kk_confidence: high
---
`src/main.cpp` uses `QApplication`. On Qt 6.10, `QApplication` handles `QEvent::Quit` by closing only widget windows, then quits. The `QQuickWindow` from `Main.qml` gets no close event, so `onClosing` and its guards (busy work, the unsaved-draft dialog, the import cleanup, the delete deadline) do not run. `QCoreApplication::quit()`, the status icon's Quit, Cmd+Q and the Dock's Quit all take this path. `QGuiApplication` alone closes every window first, so a small test program without widgets hides the problem.

`DesktopShell` (issue #40) filters `QEvent::Quit` on the application. While the main window is visible, it calls `QWindow::close()` first. When a guard refuses the close, it ignores the quit event, and on macOS that cancels the termination. The guard's final close pass then quits through `DesktopShell::closeAccepted()`, or through Qt's last-window quit when background mode is off.

Do not add a quit path that skips this filter, such as `QCoreApplication::exit()`, unless the guards must not run.

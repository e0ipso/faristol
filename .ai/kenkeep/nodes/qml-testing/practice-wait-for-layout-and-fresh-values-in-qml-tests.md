---
type: practice
title: Wait for layout and read fresh values in QML tests
description: >-
  Call waitForPolish(win) before clicking a control, and use tryVerify with a
  fresh read when the property is reassigned.
tags:
  - testing
  - qml
  - qttest
  - flaky-tests
kk_schema_version: 3
kk_id: practice-wait-for-layout-and-fresh-values-in-qml-tests
kk_derived_from: []
kk_relates_to:
  - practice-seed-window-size-in-settings-before-opening-main
kk_depends_on: []
kk_confidence: high
---
A control can be visible before the layouts give it its final position. A `mouseClick` at that point can miss it. Before a test clicks a control in the window, it calls `verify(waitForPolish(win))`. See the Copy code test in `tests/tst_connected.qml` and the helpers in `tests/tst_search.qml`.

Window polish can finish while an asynchronous `Loader` is still building a virtualized row. After positioning the results list, use `tryVerify` to find the loaded row by note ID, as `tests/tst_search.qml` does for the last result. Keep the assertions for paging, result order, and delegate counts.

`tryCompare(obj, "prop", value)` holds the object that it got at the start. When code assigns a new array or object to a property, for example `reader.links` after `findLinks()`, `tryCompare(reader.links, "length", 3)` keeps polling the old empty array and times out. Use `tryVerify(() => reader.links.length === 3, timeout, message)`, which reads the property again on each try.

A focus move that the window queues, through `restoreFocus` or `queueFocusMove` in `src/Main.qml`, does nothing when a shown control took the focus after the move was queued (`focusTakenSince`). So a test can focus a control and send `keyClick` right after a dialog closes, and the queued restore does not take the focus between the key press and release. `test_queuedFocusRestoreKeepsTakenFocus` in `tests/tst_configure.qml` covers this. Do not add a wait for that case. Queue a new focus move after a dialog closes with `win.queueFocusMove`, not with a bare `Qt.callLater`.

To check where a restore puts the focus, wait for the restore. `keyClick` and a `tryVerify` that is already true do not run calls queued with `Qt.callLater`. When the restore has no fixed target, as after `win.home()`, queue a flag with `Qt.callLater` right after the call and wait for it: queued calls run in order, so the flag is set after the restore. See `goHome` in `tests/tst_trash.qml`. Also wait for a closing dialog's `visible` to become false, not only for the state it changes: while its exit transition runs, `focusTarget` skips the restore, and when it ends the dialog gives the focus back to the window.

<!-- kk:related:start -->
# Related

- Related: [practice-seed-window-size-in-settings-before-opening-main](practice-seed-window-size-in-settings-before-opening-main.md)
<!-- kk:related:end -->

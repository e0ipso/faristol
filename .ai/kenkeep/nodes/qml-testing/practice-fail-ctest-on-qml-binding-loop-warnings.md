---
type: practice
title: Fail QML suites on binding-loop warnings with ctest FAIL_REGULAR_EXPRESSION
description: >-
  A binding loop logged while a test file loads escapes QtTest, so ctest fails
  the suites on "Binding loop detected".
tags:
  - testing
  - qml
  - ctest
  - bindings
kk_schema_version: 3
kk_id: practice-fail-ctest-on-qml-binding-loop-warnings
kk_derived_from: []
kk_relates_to:
  - map-notestyle-is-the-single-note-content-stylesheet
kk_depends_on: []
kk_confidence: high
---
A QML binding loop can show while a test file loads, before the first test function runs. QtTest cannot catch a warning logged then, so `tests/CMakeLists.txt` sets `FAIL_REGULAR_EXPRESSION "Binding loop detected"` on the suites that load `Main.qml` or `NoteStyle.qml` (`faristol.markdown-editor`, the list of Main suites, and `faristol.color-scheme`).

When you add a QML suite that opens `Main.qml` or a note view, add it to that `set_tests_properties` list.

<!-- kk:related:start -->
# Related

- Related: [map-notestyle-is-the-single-note-content-stylesheet](../editor-rendering/map-notestyle-is-the-single-note-content-stylesheet.md)
<!-- kk:related:end -->

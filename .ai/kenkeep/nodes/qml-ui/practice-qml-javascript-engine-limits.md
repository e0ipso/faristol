---
type: practice
title: Qt's QML JavaScript engine lacks some modern JS features
description: >-
  QML JS lacks flat/flatMap, matchAll, regex lookbehind and Unicode property
  classes; .pragma library scripts cannot see Qt.ColorScheme.
tags:
  - qml
  - javascript
  - qt6
  - regex
  - testing
kk_schema_version: 3
kk_id: practice-qml-javascript-engine-limits
kk_derived_from: []
kk_relates_to:
  - map-notesections-are-the-single-note-body-render-path
kk_depends_on: []
kk_confidence: high
---
The QML JavaScript engine (QV4) runs every `.js` file in `src` and the JavaScript in `tests/tst_*.qml`. On Qt 6.10 it does not have these features:

- `Array.prototype.flat` and `Array.prototype.flatMap`. Use a loop or `reduce`.
- `String.prototype.matchAll`. Loop on `RegExp.exec()` with a `g` regex, as `src/MarkdownSections.js` does.
- Regex lookbehind (`(?<=...)`, `(?<!...)`) and Unicode property classes (`\p{L}`, even with the `u` flag). Both cause `SyntaxError: Invalid regular expression`. Write explicit character classes; see the tag pattern in `src/MarkdownSections.js`.

QV4 writes an escaped slash `\/` in a regex literal as `\\/` in `RegExp.source`. Write a slash as the class `[/]`, as the resource patterns in `src/MarkdownSections.js` do, when code or a test reads or rebuilds a pattern from its source.

A `.pragma library` script, for example `src/NotebookArtwork.js`, cannot see QML enums such as `Qt.ColorScheme`. Compare with the integer value (`Qt::ColorScheme::Dark` is 2) and write a comment with the enum name.

<!-- kk:related:start -->
# Related

- Related: [map-notesections-are-the-single-note-body-render-path](../editor-rendering/map-notesections-are-the-single-note-body-render-path.md)
<!-- kk:related:end -->

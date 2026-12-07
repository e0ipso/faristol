---
type: map
title: NoteStyle is the one stylesheet for note content
description: >-
  MarkdownStyle (C++) with values from NoteStyle.qml styles note text in the
  reader, search preview and editor; NoteCodeFrame draws code chrome.
tags:
  - qml
  - cpp
  - rendering
  - editor
  - reader
  - kde
kk_schema_version: 3
kk_id: map-notestyle-is-the-single-note-content-stylesheet
kk_derived_from: []
kk_relates_to:
  - map-notesections-are-the-single-note-body-render-path
kk_depends_on: []
kk_confidence: high
---
`src/MarkdownStyle.cpp` (`MarkdownStyle`, a `QQuickItem` that draws nothing) is the one stylesheet for note content. The reader, the search preview and `src/MarkdownEditor.qml` apply it to their `QTextDocument` after they import Markdown. `src/NoteStyle.qml` sets its values from the KDE theme and units; each view places its own `NoteStyle`, so colours follow that view's colour set. Change note-content margins, indents, fonts, colours or table borders in `NoteStyle.qml`, not in a view.

The style sets presentation only. It never changes the text or the properties that `MarkdownWriter` reads, so the Markdown that the editor saves stays the same.

Code block parts that cannot be text formats (fill, accent rule, language label, Copy) are in `src/NoteCodeFrame.qml`. The reader puts code inside the frame; the editor draws a frame behind each code block. Both read their measures from the note style.

Fenced code token colours do not come from `NoteStyle`. `src/CodeHighlighting.cpp` picks the light or dark KSyntaxHighlighting theme from the application palette, and the reader and editor highlighters apply its colours as layout formats with no background, so the tokens sit on the code fill.

Every `MarkdownStyle` property shares one change signal. A binding from a style property back into the style (for example a `FontMetrics` on `style.codeLabelFont` that feeds `codeHeaderHeight`) makes a binding loop; keep such inputs on a separate object, as `labelMetrics` does.

<!-- kk:related:start -->
# Related

- Related: [map-notesections-are-the-single-note-body-render-path](map-notesections-are-the-single-note-body-render-path.md)
<!-- kk:related:end -->

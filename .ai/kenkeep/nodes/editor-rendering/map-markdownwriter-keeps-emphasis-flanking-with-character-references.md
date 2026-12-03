---
type: map
title: MarkdownWriter keeps emphasis valid with numeric character references
description: >-
  When editor-saved ** sits next to punctuation and a letter, MarkdownWriter
  writes the letter as &#NN; to satisfy CommonMark flanking.
tags:
  - markdown
  - editor
  - commonmark
kk_schema_version: 3
kk_id: map-markdownwriter-keeps-emphasis-flanking-with-character-references
kk_derived_from: []
kk_relates_to:
  - map-notesections-are-the-single-note-body-render-path
kk_depends_on: []
kk_confidence: high
---
CommonMark does not let `**` close after punctuation when a letter follows, or open before punctuation when a letter precedes it. `**(foo)**bar` would show literal asterisks in the reader.

`keepDelimitersFlanking()` in `src/MarkdownWriter.cpp` writes that neighbouring character as a numeric character reference, for example `**(foo)**&#98;ar`. The reference counts as punctuation in the source and shows the same character in the reader and the editor. Do not use inline HTML for this: the editor shows inline HTML as source text.

<!-- kk:related:start -->
# Related

- Related: [map-notesections-are-the-single-note-body-render-path](map-notesections-are-the-single-note-body-render-path.md)
<!-- kk:related:end -->

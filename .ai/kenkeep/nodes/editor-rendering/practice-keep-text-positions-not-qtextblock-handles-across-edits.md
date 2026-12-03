---
type: practice
title: 'Keep text positions, not QTextBlock handles, across document edits'
description: >-
  Removing a block separator next to a table frame invalidates a held
  QTextBlock; MarkdownDocument keeps a position and finds the block again.
tags:
  - cpp
  - qt6
  - editor
  - qtextdocument
  - tables
kk_schema_version: 3
kk_id: practice-keep-text-positions-not-qtextblock-handles-across-edits
kk_derived_from: []
kk_relates_to:
  - map-markdowndocument-registers-images-under-two-resource-names
kk_depends_on: []
kk_confidence: high
---
`src/MarkdownDocument.cpp` imports Markdown into an existing `QTextDocument` and then removes the import placeholder. That removal deletes the separator of the block before it. Next to a table frame, a `QTextBlock` held from before the edit then becomes invalid, while the text at its position stays.

Keep an integer position across such edits and find the block again with `findBlock()` after the edit. Data tied to the block (segment marks, restored source spans) is otherwise lost and the note shows as source or does not save unchanged.

<!-- kk:related:start -->
# Related

- Related: [map-markdowndocument-registers-images-under-two-resource-names](map-markdowndocument-registers-images-under-two-resource-names.md)
<!-- kk:related:end -->

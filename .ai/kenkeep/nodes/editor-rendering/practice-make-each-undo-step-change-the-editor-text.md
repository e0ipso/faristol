---
type: practice
title: Make each editor Undo change the text; test it with the event loop running
description: >-
  QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character;
  undo tests type with wait(0) between keys.
tags:
  - cpp
  - qt6
  - qtextdocument
  - editor
  - undo
  - testing
kk_schema_version: 3
kk_id: practice-make-each-undo-step-change-the-editor-text
kk_derived_from: []
kk_relates_to:
  - practice-keep-text-positions-not-qtextblock-handles-across-edits
kk_depends_on: []
kk_confidence: high
---
A typed character is a plain undo command outside any edit block. With Qt 6.10, `QTextCursor::joinPreviousEditBlock()` cannot join a later edit to it: the call starts an undo step of its own. A deferred format change after typing (a `QTimer::singleShot(0, ...)` restyle in `src/MarkdownDocument.cpp`) then becomes an Undo that changes nothing visible, and the next typed characters start another step.

So text that must join a later edit goes in as an edit block itself. For example, `MarkdownDocument::typeAfterLink()` inserts keys typed at the end of a new link without the link format, as an edit block that the next typed text joins. Deferred restyles that follow use `joinPreviousEditBlock()`.

Undo tests must type with the event loop running between keys, as a person does, or deferred restyles all run after the typing and per-keystroke steps never show. `test_everyUndoOfSlowTypingChangesTheText` in `tests/tst_markdown_editor.qml` calls `keyClick(character)` then `wait(0)` for each key, and checks that each Ctrl+Z changes the text and that Undo ends at the text before the typing. `editor.text` is the Markdown the editor saves (with escapes such as `\[`); compare what the editor shows with `shown()` (`editor.textArea.text`).

<!-- kk:related:start -->
# Related

- Related: [practice-keep-text-positions-not-qtextblock-handles-across-edits](practice-keep-text-positions-not-qtextblock-handles-across-edits.md)
<!-- kk:related:end -->

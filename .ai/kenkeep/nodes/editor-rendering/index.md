# kenkeep Index: editor-rendering

↑ Parent: [kenkeep](../index.md)

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.

> This index only orients you; leaves hold the durable guidance. Open at least one relevant leaf before acting.

## Subfolders
_None._

## Conventions (how we build)
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) to learn about: Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again. #cpp #qt6 #editor #qtextdocument #tables
- Open [**Make each editor Undo change the text; test it with the event loop running**](practice-make-each-undo-step-change-the-editor-text.md) to learn about: QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character; undo tests type with wait(0) between keys. #cpp #qt6 #qtextdocument #editor #undo #testing

## Components (what exists)
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) to learn about: The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy. #qml #reader #search #rendering
- Open [**NoteStyle is the one stylesheet for note content**](map-notestyle-is-the-single-note-content-stylesheet.md) to learn about: MarkdownStyle (C++) with values from NoteStyle.qml styles note text in the reader, search preview and editor; NoteCodeFrame draws code chrome. #qml #cpp #rendering #editor #reader #kde
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) to learn about: Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both. #cpp #qt6 #qtextdocument #images #editor
- Open [**MarkdownWriter keeps emphasis valid with numeric character references**](map-markdownwriter-keeps-emphasis-flanking-with-character-references.md) to learn about: When editor-saved ** sits next to punctuation and a letter, MarkdownWriter writes the letter as &#NN; to satisfy CommonMark flanking. #markdown #editor #commonmark

## By topic

### #editor
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Make each editor Undo change the text; test it with the event loop running**](practice-make-each-undo-step-change-the-editor-text.md) — QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character; undo tests type with wait(0) between keys.
### #cpp
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Make each editor Undo change the text; test it with the event loop running**](practice-make-each-undo-step-change-the-editor-text.md) — QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character; undo tests type with wait(0) between keys.
### #qt6
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Make each editor Undo change the text; test it with the event loop running**](practice-make-each-undo-step-change-the-editor-text.md) — QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character; undo tests type with wait(0) between keys.
### #qtextdocument
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Make each editor Undo change the text; test it with the event loop running**](practice-make-each-undo-step-change-the-editor-text.md) — QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character; undo tests type with wait(0) between keys.
### #qml
- Open [**Seed the window size in settings before a test opens Main**](../qml-testing/practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height.
- Open [**QML tests load product QML from src at run time**](../qml-testing/map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](../qml-testing/practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
### #reader
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) — The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy.
- Open [**NoteStyle is the one stylesheet for note content**](map-notestyle-is-the-single-note-content-stylesheet.md) — MarkdownStyle (C++) with values from NoteStyle.qml styles note text in the reader, search preview and editor; NoteCodeFrame draws code chrome.
### #rendering
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) — The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy.
- Open [**NoteStyle is the one stylesheet for note content**](map-notestyle-is-the-single-note-content-stylesheet.md) — MarkdownStyle (C++) with values from NoteStyle.qml styles note text in the reader, search preview and editor; NoteCodeFrame draws code chrome.
### #commonmark
- Open [**MarkdownWriter keeps emphasis valid with numeric character references**](map-markdownwriter-keeps-emphasis-flanking-with-character-references.md) — When editor-saved ** sits next to punctuation and a letter, MarkdownWriter writes the letter as &#NN; to satisfy CommonMark flanking.
### #images
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
### #kde
- Open [**Show help text in a focusable Label, not a TextEdit**](../accessibility/practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](../qml-ui/practice-build-formcard-settings-rows-from-abstractformdelegate.md) — Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls.
- Open [**Wait one frame before focusing an InlineMessage action button**](../qml-ui/practice-wait-a-frame-before-focusing-an-inlinemessage-action.md) — Kirigami InlineMessage places its action buttons (ActionToolBar) on the next frame; focus them after frameSwapped.
### #markdown
- Open [**MarkdownWriter keeps emphasis valid with numeric character references**](map-markdownwriter-keeps-emphasis-flanking-with-character-references.md) — When editor-saved ** sits next to punctuation and a letter, MarkdownWriter writes the letter as &#NN; to satisfy CommonMark flanking.
### #search
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) — The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy.
### #tables
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
### #testing
- Open [**QML tests load product QML from src at run time**](../qml-testing/map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](../qml-testing/practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](../qml-testing/practice-simulate-file-drops-with-the-harness-dragfiles.md) — QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window.
### #undo
- Open [**Make each editor Undo change the text; test it with the event loop running**](practice-make-each-undo-step-change-the-editor-text.md) — QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character; undo tests type with wait(0) between keys.
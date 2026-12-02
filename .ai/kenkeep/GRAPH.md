---
schema_version: 3
nodes_hash: 'sha256:8e9d46c47a496861aea0376bd26c5403b8ab37a92d4d8251da51de4d61a21f42'
node_count: 26
---
# kenkeep Graph

Total nodes: 26

## map-announcer-speaks-status-text-that-stays-shown

- **kind:** map
- **title:** Announcer speaks status text that stays shown past one event-loop turn
- **path:** map-announcer-speaks-status-text-that-stays-shown.md
- **tags:** accessibility, orca, qml
- **relates_to:** practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop

## map-design-captures-press-controls-by-atspi-name

- **kind:** map
- **title:** Design captures press controls by AT-SPI accessible name
- **path:** map-design-captures-press-controls-by-atspi-name.md
- **tags:** design-capture, accessibility, atspi
- **relates_to:** practice-design-captures-write-qt6-font-strings, practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop

## map-design-captures-serve-the-sample-library-through-fixture-py

- **kind:** map
- **title:** Design captures serve src/Sample.js through fixture.py
- **path:** map-design-captures-serve-the-sample-library-through-fixture-py.md
- **tags:** design-capture, fixtures, testing
- **relates_to:** map-design-captures-press-controls-by-atspi-name

## map-markdowndocument-registers-images-under-two-resource-names

- **kind:** map
- **title:** MarkdownDocument registers each note image under two resource names
- **path:** map-markdowndocument-registers-images-under-two-resource-names.md
- **tags:** cpp, qt6, qtextdocument, images, editor
- **relates_to:** map-notestyle-is-the-single-note-content-stylesheet

## map-markdownwriter-keeps-emphasis-flanking-with-character-references

- **kind:** map
- **title:** MarkdownWriter keeps emphasis valid with numeric character references
- **path:** map-markdownwriter-keeps-emphasis-flanking-with-character-references.md
- **tags:** markdown, editor, commonmark
- **relates_to:** map-notesections-are-the-single-note-body-render-path

## map-notesections-are-the-single-note-body-render-path

- **kind:** map
- **title:** NoteSections is the one render path for note bodies
- **path:** map-notesections-are-the-single-note-body-render-path.md
- **tags:** qml, reader, search, rendering
- **relates_to:** practice-qml-javascript-engine-limits

## map-notestyle-is-the-single-note-content-stylesheet

- **kind:** map
- **title:** NoteStyle is the one stylesheet for note content
- **path:** map-notestyle-is-the-single-note-content-stylesheet.md
- **tags:** qml, cpp, rendering, editor, reader, kde
- **relates_to:** map-notesections-are-the-single-note-body-render-path

## map-qml-tests-load-product-qml-from-src

- **kind:** map
- **title:** QML tests load product QML from src at run time
- **path:** map-qml-tests-load-product-qml-from-src.md
- **tags:** testing, qml, build
- **relates_to:** practice-design-captures-write-qt6-font-strings

## map-qml-tests-run-on-the-offscreen-platform

- **kind:** map
- **title:** QML tests run on Qt's offscreen platform
- **path:** map-qml-tests-run-on-the-offscreen-platform.md
- **tags:** testing, qml, offscreen, window, shortcuts
- **relates_to:** practice-seed-window-size-in-settings-before-opening-main

## practice-bind-combobox-currentindex-to-an-index-read-from-the-model

- **kind:** practice
- **title:** Bind ComboBox currentIndex to an index read from the model
- **path:** practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md
- **tags:** qml, combobox, settings, bindings
- **relates_to:** practice-read-and-write-folio-settings-explicitly

## practice-bind-harness-objects-to-testcase-properties

- **kind:** practice
- **title:** Bind harness objects to TestCase properties in QML tests
- **path:** practice-bind-harness-objects-to-testcase-properties.md
- **tags:** testing, qml, qmllint
- **relates_to:** map-qml-tests-load-product-qml-from-src

## practice-design-captures-write-qt6-font-strings

- **kind:** practice
- **title:** Design captures write Qt 6 font strings and check font weights
- **path:** practice-design-captures-write-qt6-font-strings.md
- **tags:** design-capture, fonts, qt6, kde
- **relates_to:** map-qml-tests-load-product-qml-from-src

## practice-fail-ctest-on-qml-binding-loop-warnings

- **kind:** practice
- **title:** Fail QML suites on binding-loop warnings with ctest FAIL_REGULAR_EXPRESSION
- **path:** practice-fail-ctest-on-qml-binding-loop-warnings.md
- **tags:** testing, qml, ctest, bindings
- **relates_to:** map-notestyle-is-the-single-note-content-stylesheet

## practice-joplin-file-sync-applies-only-newer-updated-time

- **kind:** practice
- **title:** Joplin file sync applies a file only when its updated_time is newer
- **path:** practice-joplin-file-sync-applies-only-newer-updated-time.md
- **tags:** joplin, sync, filesystem

## practice-keep-text-positions-not-qtextblock-handles-across-edits

- **kind:** practice
- **title:** Keep text positions, not QTextBlock handles, across document edits
- **path:** practice-keep-text-positions-not-qtextblock-handles-across-edits.md
- **tags:** cpp, qt6, editor, qtextdocument, tables
- **relates_to:** map-markdowndocument-registers-images-under-two-resource-names

## practice-measure-streaming-memory-with-peak-resident-reset

- **kind:** practice
- **title:** Measure streaming memory with a peak-resident reset and sparse files
- **path:** practice-measure-streaming-memory-with-peak-resident-reset.md
- **tags:** testing, memory, linux, attachments
- **relates_to:** practice-simulate-file-drops-with-the-harness-dragfiles

## practice-qml-javascript-engine-limits

- **kind:** practice
- **title:** Qt's QML JavaScript engine lacks some modern JS features
- **path:** practice-qml-javascript-engine-limits.md
- **tags:** qml, javascript, qt6, regex, testing
- **relates_to:** map-notesections-are-the-single-note-body-render-path

## practice-read-and-write-folio-settings-explicitly

- **kind:** practice
- **title:** Read and write stored Folio settings with value() and setValue()
- **path:** practice-read-and-write-folio-settings-explicitly.md
- **tags:** settings, qml, persistence

## practice-replace-sync-files-atomically-with-std-filesystem-rename

- **kind:** practice
- **title:** Replace files atomically with std::filesystem::rename
- **path:** practice-replace-sync-files-atomically-with-std-filesystem-rename.md
- **tags:** cpp, qt6, filesystem, sync
- **relates_to:** practice-joplin-file-sync-applies-only-newer-updated-time

## practice-run-joplin-desktop-offline-in-bubblewrap

- **kind:** practice
- **title:** Run Joplin Desktop offline in Bubblewrap for sync round-trip checks
- **path:** practice-run-joplin-desktop-offline-in-bubblewrap.md
- **tags:** joplin, sync, testing, sandbox
- **relates_to:** practice-joplin-file-sync-applies-only-newer-updated-time, practice-write-joplin-sync-item-files-without-a-final-newline

## practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop

- **kind:** practice
- **title:** Run Orca checks with a null audio sink and a forced stop
- **path:** practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md
- **tags:** accessibility, orca, testing, headless

## practice-seed-window-size-in-settings-before-opening-main

- **kind:** practice
- **title:** Seed the window size in settings before a test opens Main
- **path:** practice-seed-window-size-in-settings-before-opening-main.md
- **tags:** testing, qml, window, settings
- **relates_to:** practice-read-and-write-folio-settings-explicitly, map-qml-tests-run-on-the-offscreen-platform

## practice-show-help-text-in-a-focusable-label

- **kind:** practice
- **title:** Show help text in a focusable Label, not a TextEdit
- **path:** practice-show-help-text-in-a-focusable-label.md
- **tags:** qml, accessibility, fonts, kde
- **relates_to:** map-announcer-speaks-status-text-that-stays-shown

## practice-simulate-file-drops-with-the-harness-dragfiles

- **kind:** practice
- **title:** Simulate file drops in QML tests with fixture.dragFiles
- **path:** practice-simulate-file-drops-with-the-harness-dragfiles.md
- **tags:** testing, qml, drag-and-drop, harness
- **relates_to:** practice-bind-harness-objects-to-testcase-properties

## practice-wait-for-layout-and-fresh-values-in-qml-tests

- **kind:** practice
- **title:** Wait for layout and read fresh values in QML tests
- **path:** practice-wait-for-layout-and-fresh-values-in-qml-tests.md
- **tags:** testing, qml, qttest, flaky-tests
- **relates_to:** practice-seed-window-size-in-settings-before-opening-main

## practice-write-joplin-sync-item-files-without-a-final-newline

- **kind:** practice
- **title:** Write Joplin sync item files without a final newline
- **path:** practice-write-joplin-sync-item-files-without-a-final-newline.md
- **tags:** joplin, sync, filesystem
- **relates_to:** practice-joplin-file-sync-applies-only-newer-updated-time

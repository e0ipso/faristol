---
okf_version: '0.1'
---
# kenkeep Index

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.

> This index only orients you; leaves hold the durable guidance. Open at least one relevant leaf before acting.

## Subfolders
_None._

## Conventions (how we build)
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) to learn about: A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored. #joplin #sync #filesystem
- Open [**Read and write stored Folio settings with value() and setValue()**](practice-read-and-write-folio-settings-explicitly.md) to learn about: Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values. #settings #qml #persistence
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) to learn about: Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400. #design-capture #fonts #qt6 #kde
- Open [**Run Orca checks with a null audio sink and a forced stop**](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md) to learn about: Headless Orca checks need speech-dispatcher on libao's null driver, SIGKILL after SIGTERM, and speech assigned to phases by timestamp. #accessibility #orca #testing #headless
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) to learn about: Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height. #testing #qml #window #settings
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) to learn about: Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair. #testing #qml #qmllint
- Open [**Give buttons with & accelerators an explicit accessible name**](practice-name-accelerator-buttons-for-accessibility.md) to learn about: Qt Quick gives a button with & marks an empty accessible name; set Accessible.name without them. #qml #accessibility #orca #shortcuts
- Open [**Keep the import wizard a Qt Quick Controls Dialog**](practice-keep-the-import-wizard-a-qt-quick-controls-dialog.md) to learn about: FormCardDialog and Kirigami.Dialog drop the title-bar close button that JOPL-0167 relies on. #qml #kde #dialog #import
- Open [**Learn random sync-folder note IDs with fixture.watchSyncCreations**](practice-learn-sync-folder-note-ids-with-watchsynccreations.md) to learn about: Tests learn random sync-folder note IDs with the inotify helpers watchSyncCreations/syncCreations. #testing #qml #harness #sync #linux
- Open [**Qt's QML JavaScript engine lacks some modern JS features**](practice-qml-javascript-engine-limits.md) to learn about: QML JS lacks flat/flatMap, matchAll, regex lookbehind and Unicode property classes; .pragma library scripts cannot see Qt.ColorScheme. #qml #javascript #qt6 #regex #testing
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](practice-simulate-file-drops-with-the-harness-dragfiles.md) to learn about: QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window. #testing #qml #drag-and-drop #harness
- Open [**Store a typed SpinBox value when editing finishes**](practice-store-typed-spinbox-values-when-editing-finishes.md) to learn about: The KDE desktop SpinBox applies each typed prefix as its value; store typed values on editingFinished. #qml #kde #spinbox #settings
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) to learn about: Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target. #joplin #sync #filesystem
- Open [**Bind ComboBox currentIndex to an index read from the model**](practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md) to learn about: indexOfValue() does not notify when the model loads; compute the index from the model and restore the binding after activated. #qml #combobox #settings #bindings
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](practice-build-formcard-settings-rows-from-abstractformdelegate.md) to learn about: Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls. #qml #kde #formcard #accessibility #settings
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) to learn about: Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first. #joplin #sync #filesystem #resources #attachments
- Open [**Fail QML suites on binding-loop warnings with ctest FAIL_REGULAR_EXPRESSION**](practice-fail-ctest-on-qml-binding-loop-warnings.md) to learn about: A binding loop logged while a test file loads escapes QtTest, so ctest fails the suites on "Binding loop detected". #testing #qml #ctest #bindings
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) to learn about: Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again. #cpp #qt6 #editor #qtextdocument #tables
- Open [**Measure streaming memory with a peak-resident reset and sparse files**](practice-measure-streaming-memory-with-peak-resident-reset.md) to learn about: Tests call fixture.resetPeakMemory() (clear_refs 5) and peakMemory() (VmHWM); large attachments are sparse, zero-padded fixture files. #testing #memory #linux #attachments
- Open [**Replace files atomically with std::filesystem::rename**](practice-replace-sync-files-atomically-with-std-filesystem-rename.md) to learn about: QFile::rename refuses to overwrite a file, so an atomic replace writes a temp file and moves it with std::filesystem::rename. #cpp #qt6 #filesystem #sync
- Open [**Run Joplin Desktop offline in Bubblewrap for sync round-trip checks**](practice-run-joplin-desktop-offline-in-bubblewrap.md) to learn about: Run Joplin in a no-root Bubblewrap network namespace, start syncs via the DevTools protocol, and expect a sync ~15 s after an edit. #joplin #sync #testing #sandbox
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) to learn about: A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it. #qml #accessibility #fonts #kde
- Open [**Wait for layout and read fresh values in QML tests**](practice-wait-for-layout-and-fresh-values-in-qml-tests.md) to learn about: Call waitForPolish(win) before clicking a control, and use tryVerify with a fresh read when the property is reassigned. #testing #qml #qttest #flaky-tests

## Components (what exists)
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) to learn about: The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy. #qml #reader #search #rendering
- Open [**NoteStyle is the one stylesheet for note content**](map-notestyle-is-the-single-note-content-stylesheet.md) to learn about: MarkdownStyle (C++) with values from NoteStyle.qml styles note text in the reader, search preview and editor; NoteCodeFrame draws code chrome. #qml #cpp #rendering #editor #reader #kde
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) to learn about: Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do. #testing #qml #build
- Open [**Announcer speaks status text that stays shown past one event-loop turn**](map-announcer-speaks-status-text-that-stays-shown.md) to learn about: src/Announcer.qml announces a target's accessible name through Qt.callLater; text shown and cleared in one turn is never spoken. #accessibility #orca #qml
- Open [**Design captures press controls by AT-SPI accessible name**](map-design-captures-press-controls-by-atspi-name.md) to learn about: capture.sh opens dialogs and reads fields with docs/tools/orca-check/atspi.py by accessible name, not by screen coordinates. #design-capture #accessibility #atspi
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) to learn about: Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both. #cpp #qt6 #qtextdocument #images #editor
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) to learn about: ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key. #testing #qml #offscreen #window #shortcuts
- Open [**Design captures serve src/Sample.js through fixture.py**](map-design-captures-serve-the-sample-library-through-fixture-py.md) to learn about: Library captures run fixture.py library over loopback and seed covers as NotebookCovers in a private profile; Folio ships no sample library. #design-capture #fixtures #testing
- Open [**MarkdownWriter keeps emphasis valid with numeric character references**](map-markdownwriter-keeps-emphasis-flanking-with-character-references.md) to learn about: When editor-saved ** sits next to punctuation and a letter, MarkdownWriter writes the letter as &#NN; to satisfy CommonMark flanking. #markdown #editor #commonmark

## By topic

### #qml
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height.
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
### #testing
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height.
### #accessibility
- Open [**Announcer speaks status text that stays shown past one event-loop turn**](map-announcer-speaks-status-text-that-stays-shown.md) — src/Announcer.qml announces a target's accessible name through Qt.callLater; text shown and cleared in one turn is never spoken.
- Open [**Give buttons with & accelerators an explicit accessible name**](practice-name-accelerator-buttons-for-accessibility.md) — Qt Quick gives a button with & marks an empty accessible name; set Accessible.name without them.
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
### #kde
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](practice-build-formcard-settings-rows-from-abstractformdelegate.md) — Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls.
- Open [**Store a typed SpinBox value when editing finishes**](practice-store-typed-spinbox-values-when-editing-finishes.md) — The KDE desktop SpinBox applies each typed prefix as its value; store typed values on editingFinished.
### #sync
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) — Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target.
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
### #qt6
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**Replace files atomically with std::filesystem::rename**](practice-replace-sync-files-atomically-with-std-filesystem-rename.md) — QFile::rename refuses to overwrite a file, so an atomic replace writes a temp file and moves it with std::filesystem::rename.
### #settings
- Open [**Store a typed SpinBox value when editing finishes**](practice-store-typed-spinbox-values-when-editing-finishes.md) — The KDE desktop SpinBox applies each typed prefix as its value; store typed values on editingFinished.
- Open [**Read and write stored Folio settings with value() and setValue()**](practice-read-and-write-folio-settings-explicitly.md) — Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values.
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](practice-build-formcard-settings-rows-from-abstractformdelegate.md) — Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls.
### #cpp
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**Replace files atomically with std::filesystem::rename**](practice-replace-sync-files-atomically-with-std-filesystem-rename.md) — QFile::rename refuses to overwrite a file, so an atomic replace writes a temp file and moves it with std::filesystem::rename.
### #editor
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**NoteStyle is the one stylesheet for note content**](map-notestyle-is-the-single-note-content-stylesheet.md) — MarkdownStyle (C++) with values from NoteStyle.qml styles note text in the reader, search preview and editor; NoteCodeFrame draws code chrome.
### #filesystem
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) — Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target.
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
### #joplin
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) — Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target.
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
### #design-capture
- Open [**Design captures press controls by AT-SPI accessible name**](map-design-captures-press-controls-by-atspi-name.md) — capture.sh opens dialogs and reads fields with docs/tools/orca-check/atspi.py by accessible name, not by screen coordinates.
- Open [**Design captures serve src/Sample.js through fixture.py**](map-design-captures-serve-the-sample-library-through-fixture-py.md) — Library captures run fixture.py library over loopback and seed covers as NotebookCovers in a private profile; Folio ships no sample library.
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
### #orca
- Open [**Announcer speaks status text that stays shown past one event-loop turn**](map-announcer-speaks-status-text-that-stays-shown.md) — src/Announcer.qml announces a target's accessible name through Qt.callLater; text shown and cleared in one turn is never spoken.
- Open [**Give buttons with & accelerators an explicit accessible name**](practice-name-accelerator-buttons-for-accessibility.md) — Qt Quick gives a button with & marks an empty accessible name; set Accessible.name without them.
- Open [**Run Orca checks with a null audio sink and a forced stop**](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md) — Headless Orca checks need speech-dispatcher on libao's null driver, SIGKILL after SIGTERM, and speech assigned to phases by timestamp.
### #attachments
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
- Open [**Measure streaming memory with a peak-resident reset and sparse files**](practice-measure-streaming-memory-with-peak-resident-reset.md) — Tests call fixture.resetPeakMemory() (clear_refs 5) and peakMemory() (VmHWM); large attachments are sparse, zero-padded fixture files.
### #bindings
- Open [**Bind ComboBox currentIndex to an index read from the model**](practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md) — indexOfValue() does not notify when the model loads; compute the index from the model and restore the binding after activated.
- Open [**Fail QML suites on binding-loop warnings with ctest FAIL_REGULAR_EXPRESSION**](practice-fail-ctest-on-qml-binding-loop-warnings.md) — A binding loop logged while a test file loads escapes QtTest, so ctest fails the suites on "Binding loop detected".
### #fonts
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
### #harness
- Open [**Learn random sync-folder note IDs with fixture.watchSyncCreations**](practice-learn-sync-folder-note-ids-with-watchsynccreations.md) — Tests learn random sync-folder note IDs with the inotify helpers watchSyncCreations/syncCreations.
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](practice-simulate-file-drops-with-the-harness-dragfiles.md) — QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window.
### #linux
- Open [**Learn random sync-folder note IDs with fixture.watchSyncCreations**](practice-learn-sync-folder-note-ids-with-watchsynccreations.md) — Tests learn random sync-folder note IDs with the inotify helpers watchSyncCreations/syncCreations.
- Open [**Measure streaming memory with a peak-resident reset and sparse files**](practice-measure-streaming-memory-with-peak-resident-reset.md) — Tests call fixture.resetPeakMemory() (clear_refs 5) and peakMemory() (VmHWM); large attachments are sparse, zero-padded fixture files.
### #qtextdocument
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
### #reader
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) — The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy.
- Open [**NoteStyle is the one stylesheet for note content**](map-notestyle-is-the-single-note-content-stylesheet.md) — MarkdownStyle (C++) with values from NoteStyle.qml styles note text in the reader, search preview and editor; NoteCodeFrame draws code chrome.
### #rendering
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) — The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy.
- Open [**NoteStyle is the one stylesheet for note content**](map-notestyle-is-the-single-note-content-stylesheet.md) — MarkdownStyle (C++) with values from NoteStyle.qml styles note text in the reader, search preview and editor; NoteCodeFrame draws code chrome.
### #shortcuts
- Open [**Give buttons with & accelerators an explicit accessible name**](practice-name-accelerator-buttons-for-accessibility.md) — Qt Quick gives a button with & marks an empty accessible name; set Accessible.name without them.
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) — ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key.
### #window
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height.
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) — ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key.
### #atspi
- Open [**Design captures press controls by AT-SPI accessible name**](map-design-captures-press-controls-by-atspi-name.md) — capture.sh opens dialogs and reads fields with docs/tools/orca-check/atspi.py by accessible name, not by screen coordinates.
### #build
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
### #combobox
- Open [**Bind ComboBox currentIndex to an index read from the model**](practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md) — indexOfValue() does not notify when the model loads; compute the index from the model and restore the binding after activated.
### #commonmark
- Open [**MarkdownWriter keeps emphasis valid with numeric character references**](map-markdownwriter-keeps-emphasis-flanking-with-character-references.md) — When editor-saved ** sits next to punctuation and a letter, MarkdownWriter writes the letter as &#NN; to satisfy CommonMark flanking.
### #ctest
- Open [**Fail QML suites on binding-loop warnings with ctest FAIL_REGULAR_EXPRESSION**](practice-fail-ctest-on-qml-binding-loop-warnings.md) — A binding loop logged while a test file loads escapes QtTest, so ctest fails the suites on "Binding loop detected".
### #dialog
- Open [**Keep the import wizard a Qt Quick Controls Dialog**](practice-keep-the-import-wizard-a-qt-quick-controls-dialog.md) — FormCardDialog and Kirigami.Dialog drop the title-bar close button that JOPL-0167 relies on.
### #drag-and-drop
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](practice-simulate-file-drops-with-the-harness-dragfiles.md) — QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window.
### #fixtures
- Open [**Design captures serve src/Sample.js through fixture.py**](map-design-captures-serve-the-sample-library-through-fixture-py.md) — Library captures run fixture.py library over loopback and seed covers as NotebookCovers in a private profile; Folio ships no sample library.
### #flaky-tests
- Open [**Wait for layout and read fresh values in QML tests**](practice-wait-for-layout-and-fresh-values-in-qml-tests.md) — Call waitForPolish(win) before clicking a control, and use tryVerify with a fresh read when the property is reassigned.
### #formcard
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](practice-build-formcard-settings-rows-from-abstractformdelegate.md) — Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls.
### #headless
- Open [**Run Orca checks with a null audio sink and a forced stop**](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md) — Headless Orca checks need speech-dispatcher on libao's null driver, SIGKILL after SIGTERM, and speech assigned to phases by timestamp.
### #images
- Open [**MarkdownDocument registers each note image under two resource names**](map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
### #import
- Open [**Keep the import wizard a Qt Quick Controls Dialog**](practice-keep-the-import-wizard-a-qt-quick-controls-dialog.md) — FormCardDialog and Kirigami.Dialog drop the title-bar close button that JOPL-0167 relies on.
### #javascript
- Open [**Qt's QML JavaScript engine lacks some modern JS features**](practice-qml-javascript-engine-limits.md) — QML JS lacks flat/flatMap, matchAll, regex lookbehind and Unicode property classes; .pragma library scripts cannot see Qt.ColorScheme.
### #markdown
- Open [**MarkdownWriter keeps emphasis valid with numeric character references**](map-markdownwriter-keeps-emphasis-flanking-with-character-references.md) — When editor-saved ** sits next to punctuation and a letter, MarkdownWriter writes the letter as &#NN; to satisfy CommonMark flanking.
### #memory
- Open [**Measure streaming memory with a peak-resident reset and sparse files**](practice-measure-streaming-memory-with-peak-resident-reset.md) — Tests call fixture.resetPeakMemory() (clear_refs 5) and peakMemory() (VmHWM); large attachments are sparse, zero-padded fixture files.
### #offscreen
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) — ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key.
### #persistence
- Open [**Read and write stored Folio settings with value() and setValue()**](practice-read-and-write-folio-settings-explicitly.md) — Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values.
### #qmllint
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
### #qttest
- Open [**Wait for layout and read fresh values in QML tests**](practice-wait-for-layout-and-fresh-values-in-qml-tests.md) — Call waitForPolish(win) before clicking a control, and use tryVerify with a fresh read when the property is reassigned.
### #regex
- Open [**Qt's QML JavaScript engine lacks some modern JS features**](practice-qml-javascript-engine-limits.md) — QML JS lacks flat/flatMap, matchAll, regex lookbehind and Unicode property classes; .pragma library scripts cannot see Qt.ColorScheme.
### #resources
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
### #sandbox
- Open [**Run Joplin Desktop offline in Bubblewrap for sync round-trip checks**](practice-run-joplin-desktop-offline-in-bubblewrap.md) — Run Joplin in a no-root Bubblewrap network namespace, start syncs via the DevTools protocol, and expect a sync ~15 s after an edit.
### #search
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) — The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy.
### #spinbox
- Open [**Store a typed SpinBox value when editing finishes**](practice-store-typed-spinbox-values-when-editing-finishes.md) — The KDE desktop SpinBox applies each typed prefix as its value; store typed values on editingFinished.
### #tables
- Open [**Keep text positions, not QTextBlock handles, across document edits**](practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.

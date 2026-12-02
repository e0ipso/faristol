---
okf_version: '0.1'
---
# kenkeep Index

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.

> This index only orients you; leaves hold the durable guidance. Open at least one relevant leaf before acting.

## Subfolders
_None._

## Conventions (how we build)
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) to learn about: Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400. #design-capture #fonts #qt6 #kde
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) to learn about: A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored. #joplin #sync #filesystem
- Open [**Read and write stored Folio settings with value() and setValue()**](practice-read-and-write-folio-settings-explicitly.md) to learn about: Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values. #settings #qml #persistence
- Open [**Run Orca checks with a null audio sink and a forced stop**](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md) to learn about: Headless Orca checks need speech-dispatcher on libao's null driver, SIGKILL after SIGTERM, and speech assigned to phases by timestamp. #accessibility #orca #testing #headless
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) to learn about: Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height. #testing #qml #window #settings
- Open [**Qt's QML JavaScript engine lacks some modern JS features**](practice-qml-javascript-engine-limits.md) to learn about: QML JS lacks flat/flatMap, matchAll, regex lookbehind and Unicode property classes; .pragma library scripts cannot see Qt.ColorScheme. #qml #javascript #qt6 #regex #testing
- Open [**Bind ComboBox currentIndex to an index read from the model**](practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md) to learn about: indexOfValue() does not notify when the model loads; compute the index from the model and restore the binding after activated. #qml #combobox #settings #bindings
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) to learn about: Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair. #testing #qml #qmllint
- Open [**Replace files atomically with std::filesystem::rename**](practice-replace-sync-files-atomically-with-std-filesystem-rename.md) to learn about: QFile::rename refuses to overwrite a file, so an atomic replace writes a temp file and moves it with std::filesystem::rename. #cpp #qt6 #filesystem #sync
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) to learn about: A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it. #qml #accessibility #fonts #kde
- Open [**Wait for layout and read fresh values in QML tests**](practice-wait-for-layout-and-fresh-values-in-qml-tests.md) to learn about: Call waitForPolish(win) before clicking a control, and use tryVerify with a fresh read when the property is reassigned. #testing #qml #qttest #flaky-tests
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) to learn about: Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target. #joplin #sync #filesystem

## Components (what exists)
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) to learn about: The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy. #qml #reader #search #rendering
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) to learn about: Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do. #testing #qml #build
- Open [**Announcer speaks status text that stays shown past one event-loop turn**](map-announcer-speaks-status-text-that-stays-shown.md) to learn about: src/Announcer.qml announces a target's accessible name through Qt.callLater; text shown and cleared in one turn is never spoken. #accessibility #orca #qml
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) to learn about: ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key. #testing #qml #offscreen #window #shortcuts
- Open [**Design captures press controls by AT-SPI accessible name**](map-design-captures-press-controls-by-atspi-name.md) to learn about: capture.sh opens dialogs and reads fields with docs/tools/orca-check/atspi.py by accessible name, not by screen coordinates. #design-capture #accessibility #atspi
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
- Open [**Run Orca checks with a null audio sink and a forced stop**](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md) — Headless Orca checks need speech-dispatcher on libao's null driver, SIGKILL after SIGTERM, and speech assigned to phases by timestamp.
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
### #filesystem
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) — Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target.
- Open [**Replace files atomically with std::filesystem::rename**](practice-replace-sync-files-atomically-with-std-filesystem-rename.md) — QFile::rename refuses to overwrite a file, so an atomic replace writes a temp file and moves it with std::filesystem::rename.
### #qt6
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
- Open [**Replace files atomically with std::filesystem::rename**](practice-replace-sync-files-atomically-with-std-filesystem-rename.md) — QFile::rename refuses to overwrite a file, so an atomic replace writes a temp file and moves it with std::filesystem::rename.
- Open [**Qt's QML JavaScript engine lacks some modern JS features**](practice-qml-javascript-engine-limits.md) — QML JS lacks flat/flatMap, matchAll, regex lookbehind and Unicode property classes; .pragma library scripts cannot see Qt.ColorScheme.
### #settings
- Open [**Read and write stored Folio settings with value() and setValue()**](practice-read-and-write-folio-settings-explicitly.md) — Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values.
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height.
- Open [**Bind ComboBox currentIndex to an index read from the model**](practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md) — indexOfValue() does not notify when the model loads; compute the index from the model and restore the binding after activated.
### #sync
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) — Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target.
- Open [**Replace files atomically with std::filesystem::rename**](practice-replace-sync-files-atomically-with-std-filesystem-rename.md) — QFile::rename refuses to overwrite a file, so an atomic replace writes a temp file and moves it with std::filesystem::rename.
### #design-capture
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
- Open [**Design captures press controls by AT-SPI accessible name**](map-design-captures-press-controls-by-atspi-name.md) — capture.sh opens dialogs and reads fields with docs/tools/orca-check/atspi.py by accessible name, not by screen coordinates.
### #fonts
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
### #joplin
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) — Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target.
### #kde
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
### #orca
- Open [**Run Orca checks with a null audio sink and a forced stop**](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md) — Headless Orca checks need speech-dispatcher on libao's null driver, SIGKILL after SIGTERM, and speech assigned to phases by timestamp.
- Open [**Announcer speaks status text that stays shown past one event-loop turn**](map-announcer-speaks-status-text-that-stays-shown.md) — src/Announcer.qml announces a target's accessible name through Qt.callLater; text shown and cleared in one turn is never spoken.
### #window
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height.
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) — ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key.
### #atspi
- Open [**Design captures press controls by AT-SPI accessible name**](map-design-captures-press-controls-by-atspi-name.md) — capture.sh opens dialogs and reads fields with docs/tools/orca-check/atspi.py by accessible name, not by screen coordinates.
### #bindings
- Open [**Bind ComboBox currentIndex to an index read from the model**](practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md) — indexOfValue() does not notify when the model loads; compute the index from the model and restore the binding after activated.
### #build
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
### #combobox
- Open [**Bind ComboBox currentIndex to an index read from the model**](practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md) — indexOfValue() does not notify when the model loads; compute the index from the model and restore the binding after activated.
### #commonmark
- Open [**MarkdownWriter keeps emphasis valid with numeric character references**](map-markdownwriter-keeps-emphasis-flanking-with-character-references.md) — When editor-saved ** sits next to punctuation and a letter, MarkdownWriter writes the letter as &#NN; to satisfy CommonMark flanking.
### #cpp
- Open [**Replace files atomically with std::filesystem::rename**](practice-replace-sync-files-atomically-with-std-filesystem-rename.md) — QFile::rename refuses to overwrite a file, so an atomic replace writes a temp file and moves it with std::filesystem::rename.
### #editor
- Open [**MarkdownWriter keeps emphasis valid with numeric character references**](map-markdownwriter-keeps-emphasis-flanking-with-character-references.md) — When editor-saved ** sits next to punctuation and a letter, MarkdownWriter writes the letter as &#NN; to satisfy CommonMark flanking.
### #flaky-tests
- Open [**Wait for layout and read fresh values in QML tests**](practice-wait-for-layout-and-fresh-values-in-qml-tests.md) — Call waitForPolish(win) before clicking a control, and use tryVerify with a fresh read when the property is reassigned.
### #headless
- Open [**Run Orca checks with a null audio sink and a forced stop**](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md) — Headless Orca checks need speech-dispatcher on libao's null driver, SIGKILL after SIGTERM, and speech assigned to phases by timestamp.
### #javascript
- Open [**Qt's QML JavaScript engine lacks some modern JS features**](practice-qml-javascript-engine-limits.md) — QML JS lacks flat/flatMap, matchAll, regex lookbehind and Unicode property classes; .pragma library scripts cannot see Qt.ColorScheme.
### #markdown
- Open [**MarkdownWriter keeps emphasis valid with numeric character references**](map-markdownwriter-keeps-emphasis-flanking-with-character-references.md) — When editor-saved ** sits next to punctuation and a letter, MarkdownWriter writes the letter as &#NN; to satisfy CommonMark flanking.
### #offscreen
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) — ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key.
### #persistence
- Open [**Read and write stored Folio settings with value() and setValue()**](practice-read-and-write-folio-settings-explicitly.md) — Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values.
### #qmllint
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
### #qttest
- Open [**Wait for layout and read fresh values in QML tests**](practice-wait-for-layout-and-fresh-values-in-qml-tests.md) — Call waitForPolish(win) before clicking a control, and use tryVerify with a fresh read when the property is reassigned.
### #reader
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) — The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy.
### #regex
- Open [**Qt's QML JavaScript engine lacks some modern JS features**](practice-qml-javascript-engine-limits.md) — QML JS lacks flat/flatMap, matchAll, regex lookbehind and Unicode property classes; .pragma library scripts cannot see Qt.ColorScheme.
### #rendering
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) — The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy.
### #search
- Open [**NoteSections is the one render path for note bodies**](map-notesections-are-the-single-note-body-render-path.md) — The reader and the search preview both draw note bodies with NoteSections/NoteSection in src/Main.qml; extend those, not a copy.
### #shortcuts
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) — ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key.

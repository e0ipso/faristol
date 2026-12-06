# kenkeep Index: qml-testing

↑ Parent: [kenkeep](../index.md)

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.

> This index only orients you; leaves hold the durable guidance. Open at least one relevant leaf before acting.

## Subfolders
_None._

## Conventions (how we build)
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) to learn about: Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height. #testing #qml #window #settings
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](practice-simulate-file-drops-with-the-harness-dragfiles.md) to learn about: QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window. #testing #qml #drag-and-drop #harness
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) to learn about: Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair. #testing #qml #qmllint
- Open [**Learn random sync-folder note IDs with fixture.watchSyncCreations**](practice-learn-sync-folder-note-ids-with-watchsynccreations.md) to learn about: Tests learn random sync-folder note IDs with the inotify helpers watchSyncCreations/syncCreations. #testing #qml #harness #sync #linux
- Open [**Measure streaming memory with a peak-resident reset and sparse files**](practice-measure-streaming-memory-with-peak-resident-reset.md) to learn about: Tests call fixture.resetPeakMemory() (clear_refs 5) and peakMemory() (VmHWM); large attachments are sparse, zero-padded fixture files. #testing #memory #linux #attachments
- Open [**Fail QML suites on binding-loop warnings with ctest FAIL_REGULAR_EXPRESSION**](practice-fail-ctest-on-qml-binding-loop-warnings.md) to learn about: A binding loop logged while a test file loads escapes QtTest, so ctest fails the suites on "Binding loop detected". #testing #qml #ctest #bindings
- Open [**Wait for layout and read fresh values in QML tests**](practice-wait-for-layout-and-fresh-values-in-qml-tests.md) to learn about: Call waitForPolish(win) before clicking a control, and use tryVerify with a fresh read when the property is reassigned. #testing #qml #qttest #flaky-tests

## Components (what exists)
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) to learn about: Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do. #testing #qml #build
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) to learn about: ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key. #testing #qml #offscreen #window #shortcuts

## By topic

### #testing
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](practice-simulate-file-drops-with-the-harness-dragfiles.md) — QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window.
### #qml
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height.
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
### #harness
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](practice-simulate-file-drops-with-the-harness-dragfiles.md) — QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window.
- Open [**Learn random sync-folder note IDs with fixture.watchSyncCreations**](practice-learn-sync-folder-note-ids-with-watchsynccreations.md) — Tests learn random sync-folder note IDs with the inotify helpers watchSyncCreations/syncCreations.
### #linux
- Open [**Learn random sync-folder note IDs with fixture.watchSyncCreations**](practice-learn-sync-folder-note-ids-with-watchsynccreations.md) — Tests learn random sync-folder note IDs with the inotify helpers watchSyncCreations/syncCreations.
- Open [**Measure streaming memory with a peak-resident reset and sparse files**](practice-measure-streaming-memory-with-peak-resident-reset.md) — Tests call fixture.resetPeakMemory() (clear_refs 5) and peakMemory() (VmHWM); large attachments are sparse, zero-padded fixture files.
### #window
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) — ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key.
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height.
### #attachments
- Open [**Measure streaming memory with a peak-resident reset and sparse files**](practice-measure-streaming-memory-with-peak-resident-reset.md) — Tests call fixture.resetPeakMemory() (clear_refs 5) and peakMemory() (VmHWM); large attachments are sparse, zero-padded fixture files.
- Open [**Deliver HTTPS upload refusals before closing TLS**](../practice-deliver-https-upload-refusals-before-closing-tls.md) — Stage uploads before Qt dispatch. On early HTTP 413, send the response, discard a bounded body, then close TLS.
- Open [**Delete a library resource only when no note can link it**](../joplin-sync/practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
### #bindings
- Open [**Bind ComboBox currentIndex to an index read from the model**](../qml-ui/practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md) — indexOfValue() does not notify when the model loads; compute the index from the model and restore the binding after activated.
- Open [**Fail QML suites on binding-loop warnings with ctest FAIL_REGULAR_EXPRESSION**](practice-fail-ctest-on-qml-binding-loop-warnings.md) — A binding loop logged while a test file loads escapes QtTest, so ctest fails the suites on "Binding loop detected".
### #build
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
### #ctest
- Open [**Fail QML suites on binding-loop warnings with ctest FAIL_REGULAR_EXPRESSION**](practice-fail-ctest-on-qml-binding-loop-warnings.md) — A binding loop logged while a test file loads escapes QtTest, so ctest fails the suites on "Binding loop detected".
### #drag-and-drop
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](practice-simulate-file-drops-with-the-harness-dragfiles.md) — QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window.
- Open [**Put a note drag source under its row, not over it**](../qml-ui/practice-put-note-drag-sources-under-the-row.md) — A DragHandler takes every press it sees, so NoteDragSource sits under the row at z: -1; offscreen tests send the drop with dragMimeData.
### #flaky-tests
- Open [**Wait for layout and read fresh values in QML tests**](practice-wait-for-layout-and-fresh-values-in-qml-tests.md) — Call waitForPolish(win) before clicking a control, and use tryVerify with a fresh read when the property is reassigned.
### #memory
- Open [**Measure streaming memory with a peak-resident reset and sparse files**](practice-measure-streaming-memory-with-peak-resident-reset.md) — Tests call fixture.resetPeakMemory() (clear_refs 5) and peakMemory() (VmHWM); large attachments are sparse, zero-padded fixture files.
### #offscreen
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) — ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key.
- Open [**Put a note drag source under its row, not over it**](../qml-ui/practice-put-note-drag-sources-under-the-row.md) — A DragHandler takes every press it sees, so NoteDragSource sits under the row at z: -1; offscreen tests send the drop with dragMimeData.
### #qmllint
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
### #qttest
- Open [**Wait for layout and read fresh values in QML tests**](practice-wait-for-layout-and-fresh-values-in-qml-tests.md) — Call waitForPolish(win) before clicking a control, and use tryVerify with a fresh read when the property is reassigned.
### #settings
- Open [**Store a typed SpinBox value when editing finishes**](../qml-ui/practice-store-typed-spinbox-values-when-editing-finishes.md) — The KDE desktop SpinBox applies each typed prefix as its value; store typed values on editingFinished.
- Open [**Read and write stored Faristol settings with value() and setValue()**](../qml-ui/practice-read-and-write-faristol-settings-explicitly.md) — Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values.
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](../qml-ui/practice-build-formcard-settings-rows-from-abstractformdelegate.md) — Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls.
### #shortcuts
- Open [**QML tests run on Qt's offscreen platform**](map-qml-tests-run-on-the-offscreen-platform.md) — ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key.
- Open [**Give & accelerator buttons an accessible name; mark them only while enabled**](../accessibility/practice-name-accelerator-buttons-for-accessibility.md) — Qt Quick gives a button with & marks an empty accessible name and keeps the enabled state its accelerator had at registration.
### #sync
- Open [**Joplin file sync applies a file only when its updated_time is newer**](../joplin-sync/practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
- Open [**Write Joplin sync item files without a final newline**](../joplin-sync/practice-write-joplin-sync-item-files-without-a-final-newline.md) — Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target.
- Open [**Delete a library resource only when no note can link it**](../joplin-sync/practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
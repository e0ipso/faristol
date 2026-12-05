# kenkeep Index: qml-ui

↑ Parent: [kenkeep](../index.md)

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.

> This index only orients you; leaves hold the durable guidance. Open at least one relevant leaf before acting.

## Subfolders
_None._

## Conventions (how we build)
- Open [**Read and write stored Faristol settings with value() and setValue()**](practice-read-and-write-faristol-settings-explicitly.md) to learn about: Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values. #settings #qml #persistence
- Open [**Keep the import wizard a Qt Quick Controls Dialog**](practice-keep-the-import-wizard-a-qt-quick-controls-dialog.md) to learn about: FormCardDialog and Kirigami.Dialog drop the title-bar close button that JOPL-0167 relies on. #qml #kde #dialog #import
- Open [**Qt's QML JavaScript engine lacks some modern JS features**](practice-qml-javascript-engine-limits.md) to learn about: QML JS lacks flat/flatMap, matchAll, regex lookbehind and Unicode property classes; .pragma library scripts cannot see Qt.ColorScheme. #qml #javascript #qt6 #regex #testing
- Open [**Store a typed SpinBox value when editing finishes**](practice-store-typed-spinbox-values-when-editing-finishes.md) to learn about: The KDE desktop SpinBox applies each typed prefix as its value; store typed values on editingFinished. #qml #kde #spinbox #settings
- Open [**Bind ComboBox currentIndex to an index read from the model**](practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md) to learn about: indexOfValue() does not notify when the model loads; compute the index from the model and restore the binding after activated. #qml #combobox #settings #bindings
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](practice-build-formcard-settings-rows-from-abstractformdelegate.md) to learn about: Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls. #qml #kde #formcard #accessibility #settings
- Open [**Put a note drag source under its row, not over it**](practice-put-note-drag-sources-under-the-row.md) to learn about: A DragHandler takes every press it sees, so NoteDragSource sits under the row at z: -1; offscreen tests send the drop with dragMimeData. #qml #drag-and-drop #testing #offscreen
- Open [**Wait one frame before focusing an InlineMessage action button**](practice-wait-a-frame-before-focusing-an-inlinemessage-action.md) to learn about: Kirigami InlineMessage places its action buttons (ActionToolBar) on the next frame; focus them after frameSwapped. #qml #kde #kirigami #focus #accessibility

## Components (what exists)
_None yet._

## By topic

### #qml
- Open [**Seed the window size in settings before a test opens Main**](../qml-testing/practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height.
- Open [**QML tests load product QML from src at run time**](../qml-testing/map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](../qml-testing/practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
### #kde
- Open [**Show help text in a focusable Label, not a TextEdit**](../accessibility/practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](practice-build-formcard-settings-rows-from-abstractformdelegate.md) — Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls.
- Open [**Wait one frame before focusing an InlineMessage action button**](practice-wait-a-frame-before-focusing-an-inlinemessage-action.md) — Kirigami InlineMessage places its action buttons (ActionToolBar) on the next frame; focus them after frameSwapped.
### #settings
- Open [**Store a typed SpinBox value when editing finishes**](practice-store-typed-spinbox-values-when-editing-finishes.md) — The KDE desktop SpinBox applies each typed prefix as its value; store typed values on editingFinished.
- Open [**Read and write stored Faristol settings with value() and setValue()**](practice-read-and-write-faristol-settings-explicitly.md) — Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values.
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](practice-build-formcard-settings-rows-from-abstractformdelegate.md) — Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls.
### #accessibility
- Open [**Announcer speaks status text that stays shown past one event-loop turn**](../accessibility/map-announcer-speaks-status-text-that-stays-shown.md) — src/Announcer.qml speaks a target's name via the shared AnnouncementQueue; same-turn messages join, and text cleared in one turn is never spoken.
- Open [**Give & accelerator buttons an accessible name; mark them only while enabled**](../accessibility/practice-name-accelerator-buttons-for-accessibility.md) — Qt Quick gives a button with & marks an empty accessible name and keeps the enabled state its accelerator had at registration.
- Open [**Show help text in a focusable Label, not a TextEdit**](../accessibility/practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
### #testing
- Open [**QML tests load product QML from src at run time**](../qml-testing/map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](../qml-testing/practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](../qml-testing/practice-simulate-file-drops-with-the-harness-dragfiles.md) — QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window.
### #bindings
- Open [**Bind ComboBox currentIndex to an index read from the model**](practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md) — indexOfValue() does not notify when the model loads; compute the index from the model and restore the binding after activated.
- Open [**Fail QML suites on binding-loop warnings with ctest FAIL_REGULAR_EXPRESSION**](../qml-testing/practice-fail-ctest-on-qml-binding-loop-warnings.md) — A binding loop logged while a test file loads escapes QtTest, so ctest fails the suites on "Binding loop detected".
### #combobox
- Open [**Bind ComboBox currentIndex to an index read from the model**](practice-bind-combobox-currentindex-to-an-index-read-from-the-model.md) — indexOfValue() does not notify when the model loads; compute the index from the model and restore the binding after activated.
### #dialog
- Open [**Keep the import wizard a Qt Quick Controls Dialog**](practice-keep-the-import-wizard-a-qt-quick-controls-dialog.md) — FormCardDialog and Kirigami.Dialog drop the title-bar close button that JOPL-0167 relies on.
### #drag-and-drop
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](../qml-testing/practice-simulate-file-drops-with-the-harness-dragfiles.md) — QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window.
- Open [**Put a note drag source under its row, not over it**](practice-put-note-drag-sources-under-the-row.md) — A DragHandler takes every press it sees, so NoteDragSource sits under the row at z: -1; offscreen tests send the drop with dragMimeData.
### #focus
- Open [**Wait one frame before focusing an InlineMessage action button**](practice-wait-a-frame-before-focusing-an-inlinemessage-action.md) — Kirigami InlineMessage places its action buttons (ActionToolBar) on the next frame; focus them after frameSwapped.
### #formcard
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](practice-build-formcard-settings-rows-from-abstractformdelegate.md) — Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls.
### #import
- Open [**Keep the import wizard a Qt Quick Controls Dialog**](practice-keep-the-import-wizard-a-qt-quick-controls-dialog.md) — FormCardDialog and Kirigami.Dialog drop the title-bar close button that JOPL-0167 relies on.
### #javascript
- Open [**Qt's QML JavaScript engine lacks some modern JS features**](practice-qml-javascript-engine-limits.md) — QML JS lacks flat/flatMap, matchAll, regex lookbehind and Unicode property classes; .pragma library scripts cannot see Qt.ColorScheme.
### #kirigami
- Open [**Wait one frame before focusing an InlineMessage action button**](practice-wait-a-frame-before-focusing-an-inlinemessage-action.md) — Kirigami InlineMessage places its action buttons (ActionToolBar) on the next frame; focus them after frameSwapped.
### #offscreen
- Open [**QML tests run on Qt's offscreen platform**](../qml-testing/map-qml-tests-run-on-the-offscreen-platform.md) — ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key.
- Open [**Put a note drag source under its row, not over it**](practice-put-note-drag-sources-under-the-row.md) — A DragHandler takes every press it sees, so NoteDragSource sits under the row at z: -1; offscreen tests send the drop with dragMimeData.
### #persistence
- Open [**Read and write stored Faristol settings with value() and setValue()**](practice-read-and-write-faristol-settings-explicitly.md) — Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values.
### #qt6
- Open [**Keep text positions, not QTextBlock handles, across document edits**](../editor-rendering/practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**MarkdownDocument registers each note image under two resource names**](../editor-rendering/map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Make each editor Undo change the text; test it with the event loop running**](../editor-rendering/practice-make-each-undo-step-change-the-editor-text.md) — QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character; undo tests type with wait(0) between keys.
### #regex
- Open [**Qt's QML JavaScript engine lacks some modern JS features**](practice-qml-javascript-engine-limits.md) — QML JS lacks flat/flatMap, matchAll, regex lookbehind and Unicode property classes; .pragma library scripts cannot see Qt.ColorScheme.
### #spinbox
- Open [**Store a typed SpinBox value when editing finishes**](practice-store-typed-spinbox-values-when-editing-finishes.md) — The KDE desktop SpinBox applies each typed prefix as its value; store typed values on editingFinished.
# kenkeep Index: design-capture

↑ Parent: [kenkeep](../index.md)

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.

> This index only orients you; leaves hold the durable guidance. Open at least one relevant leaf before acting.

## Subfolders
_None._

## Conventions (how we build)
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) to learn about: Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400. #design-capture #fonts #qt6 #kde

## Components (what exists)
- Open [**Design captures press controls by AT-SPI accessible name**](map-design-captures-press-controls-by-atspi-name.md) to learn about: capture.sh opens dialogs and reads fields with docs/tools/orca-check/atspi.py by accessible name, not by screen coordinates. #design-capture #accessibility #atspi
- Open [**Design captures serve src/Sample.js through fixture.py**](map-design-captures-serve-the-sample-library-through-fixture-py.md) to learn about: Library captures run fixture.py library over loopback and seed covers as NotebookCovers in a private profile; Faristol ships no sample library. #design-capture #fixtures #testing

## By topic

### #design-capture
- Open [**Design captures press controls by AT-SPI accessible name**](map-design-captures-press-controls-by-atspi-name.md) — capture.sh opens dialogs and reads fields with docs/tools/orca-check/atspi.py by accessible name, not by screen coordinates.
- Open [**Design captures serve src/Sample.js through fixture.py**](map-design-captures-serve-the-sample-library-through-fixture-py.md) — Library captures run fixture.py library over loopback and seed covers as NotebookCovers in a private profile; Faristol ships no sample library.
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
### #accessibility
- Open [**Announcer speaks status text that stays shown past one event-loop turn**](../accessibility/map-announcer-speaks-status-text-that-stays-shown.md) — src/Announcer.qml speaks a target's name via the shared AnnouncementQueue; same-turn messages join, and text cleared in one turn is never spoken.
- Open [**Give & accelerator buttons an accessible name; mark them only while enabled**](../accessibility/practice-name-accelerator-buttons-for-accessibility.md) — Qt Quick gives a button with & marks an empty accessible name and keeps the enabled state its accelerator had at registration.
- Open [**Show help text in a focusable Label, not a TextEdit**](../accessibility/practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
### #atspi
- Open [**Design captures press controls by AT-SPI accessible name**](map-design-captures-press-controls-by-atspi-name.md) — capture.sh opens dialogs and reads fields with docs/tools/orca-check/atspi.py by accessible name, not by screen coordinates.
### #fixtures
- Open [**Design captures serve src/Sample.js through fixture.py**](map-design-captures-serve-the-sample-library-through-fixture-py.md) — Library captures run fixture.py library over loopback and seed covers as NotebookCovers in a private profile; Faristol ships no sample library.
### #fonts
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
- Open [**Show help text in a focusable Label, not a TextEdit**](../accessibility/practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
### #kde
- Open [**Show help text in a focusable Label, not a TextEdit**](../accessibility/practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](../qml-ui/practice-build-formcard-settings-rows-from-abstractformdelegate.md) — Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls.
- Open [**Wait one frame before focusing an InlineMessage action button**](../qml-ui/practice-wait-a-frame-before-focusing-an-inlinemessage-action.md) — Kirigami InlineMessage places its action buttons (ActionToolBar) on the next frame; focus them after frameSwapped.
### #qt6
- Open [**Keep text positions, not QTextBlock handles, across document edits**](../editor-rendering/practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**MarkdownDocument registers each note image under two resource names**](../editor-rendering/map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Make each editor Undo change the text; test it with the event loop running**](../editor-rendering/practice-make-each-undo-step-change-the-editor-text.md) — QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character; undo tests type with wait(0) between keys.
### #testing
- Open [**QML tests load product QML from src at run time**](../qml-testing/map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](../qml-testing/practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](../qml-testing/practice-simulate-file-drops-with-the-harness-dragfiles.md) — QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window.
---
okf_version: '0.1'
---
# kenkeep Index

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.

> This index only orients you; leaves hold the durable guidance. Open at least one relevant leaf before acting.

## Subfolders
- Load [`accessibility/`](accessibility/index.md) for more information on screen-reader announcements, accessible names, focusable help text and headless Orca checks; read before adding spoken status, accelerators or Orca checks.
- Load [`design-capture/`](design-capture/index.md) for more information on the native design-capture tool, its fixture library, AT-SPI controls and font strings; read before running or changing docs/tools/design-capture.
- Load [`editor-rendering/`](editor-rendering/index.md) for more information on the Markdown editor, note rendering paths and QTextDocument edits and undo; read before changing the editor, the reader or note styling.
- Load [`joplin-sync/`](joplin-sync/index.md) for more information on Joplin sync folder and service formats, resource deletes and offline Joplin round trips; read before writing sync files, deleting resources or testing against Joplin Desktop.
- Load [`qml-testing/`](qml-testing/index.md) for more information on how QML tests run and the harness helpers for drops, sync IDs, memory and window size; read before writing or debugging a QML test.
- Load [`qml-ui/`](qml-ui/index.md) for more information on QML and KDE control gotchas for settings, dialogs, combo and spin boxes, drags, focus and the QML JS engine; read before changing QML views or settings.

## Conventions (how we build)
- Open [**Deliver HTTPS upload refusals before closing TLS**](practice-deliver-https-upload-refusals-before-closing-tls.md) to learn about: Stage uploads before Qt dispatch. On early HTTP 413, send the response, discard a bounded body, then close TLS. #attachments #https #qt #tls
- Open [**QApplication quit does not close the QML main window**](practice-qapplication-quit-skips-qquickwindow-close-guards.md) to learn about: QApplication's Quit closes only widgets, so Main's onClosing guards never run; DesktopShell closes the window first (issue #40). #qt6 #qml #quit #close #macos

## Components (what exists)
_None yet._

## By topic

### #attachments
- Open [**Measure streaming memory with a peak-resident reset and sparse files**](qml-testing/practice-measure-streaming-memory-with-peak-resident-reset.md) — Tests call fixture.resetPeakMemory() (clear_refs 5) and peakMemory() (VmHWM); large attachments are sparse, zero-padded fixture files.
- Open [**Deliver HTTPS upload refusals before closing TLS**](practice-deliver-https-upload-refusals-before-closing-tls.md) — Stage uploads before Qt dispatch. On early HTTP 413, send the response, discard a bounded body, then close TLS.
- Open [**Delete a library resource only when no note can link it**](joplin-sync/practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
### #close
- Open [**QApplication quit does not close the QML main window**](practice-qapplication-quit-skips-qquickwindow-close-guards.md) — QApplication's Quit closes only widgets, so Main's onClosing guards never run; DesktopShell closes the window first (issue #40).
### #https
- Open [**Deliver HTTPS upload refusals before closing TLS**](practice-deliver-https-upload-refusals-before-closing-tls.md) — Stage uploads before Qt dispatch. On early HTTP 413, send the response, discard a bounded body, then close TLS.
### #macos
- Open [**QApplication quit does not close the QML main window**](practice-qapplication-quit-skips-qquickwindow-close-guards.md) — QApplication's Quit closes only widgets, so Main's onClosing guards never run; DesktopShell closes the window first (issue #40).
### #qml
- Open [**Seed the window size in settings before a test opens Main**](qml-testing/practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height.
- Open [**QML tests load product QML from src at run time**](qml-testing/map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](qml-testing/practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
### #qt
- Open [**Deliver HTTPS upload refusals before closing TLS**](practice-deliver-https-upload-refusals-before-closing-tls.md) — Stage uploads before Qt dispatch. On early HTTP 413, send the response, discard a bounded body, then close TLS.
### #qt6
- Open [**Keep text positions, not QTextBlock handles, across document edits**](editor-rendering/practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**MarkdownDocument registers each note image under two resource names**](editor-rendering/map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Make each editor Undo change the text; test it with the event loop running**](editor-rendering/practice-make-each-undo-step-change-the-editor-text.md) — QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character; undo tests type with wait(0) between keys.
### #quit
- Open [**QApplication quit does not close the QML main window**](practice-qapplication-quit-skips-qquickwindow-close-guards.md) — QApplication's Quit closes only widgets, so Main's onClosing guards never run; DesktopShell closes the window first (issue #40).
### #tls
- Open [**Deliver HTTPS upload refusals before closing TLS**](practice-deliver-https-upload-refusals-before-closing-tls.md) — Stage uploads before Qt dispatch. On early HTTP 413, send the response, discard a bounded body, then close TLS.

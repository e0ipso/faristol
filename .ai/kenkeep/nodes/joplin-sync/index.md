# kenkeep Index: joplin-sync

↑ Parent: [kenkeep](../index.md)

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.

> This index only orients you; leaves hold the durable guidance. Open at least one relevant leaf before acting.

## Subfolders
_None._

## Conventions (how we build)
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) to learn about: A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored. #joplin #sync #filesystem
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) to learn about: Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target. #joplin #sync #filesystem
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) to learn about: Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first. #joplin #sync #filesystem #resources #attachments
- Open [**Replace files atomically with std::filesystem::rename**](practice-replace-sync-files-atomically-with-std-filesystem-rename.md) to learn about: QFile::rename refuses to overwrite a file, so an atomic replace writes a temp file and moves it with std::filesystem::rename. #cpp #qt6 #filesystem #sync
- Open [**Run Joplin Desktop offline in Bubblewrap for sync round-trip checks**](practice-run-joplin-desktop-offline-in-bubblewrap.md) to learn about: Run Joplin in a no-root Bubblewrap network namespace, start syncs via the DevTools protocol, and expect a sync ~15 s after an edit. #joplin #sync #testing #sandbox

## Components (what exists)
_None yet._

## By topic

### #sync
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) — Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target.
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
### #filesystem
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) — Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target.
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
### #joplin
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
- Open [**Write Joplin sync item files without a final newline**](practice-write-joplin-sync-item-files-without-a-final-newline.md) — Joplin skips a sync item file that ends with a newline (Missing required property: type_) and never clears temp/ in a File system target.
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
### #attachments
- Open [**Measure streaming memory with a peak-resident reset and sparse files**](../qml-testing/practice-measure-streaming-memory-with-peak-resident-reset.md) — Tests call fixture.resetPeakMemory() (clear_refs 5) and peakMemory() (VmHWM); large attachments are sparse, zero-padded fixture files.
- Open [**Deliver HTTPS upload refusals before closing TLS**](../practice-deliver-https-upload-refusals-before-closing-tls.md) — Stage uploads before Qt dispatch. On early HTTP 413, send the response, discard a bounded body, then close TLS.
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
### #cpp
- Open [**Keep text positions, not QTextBlock handles, across document edits**](../editor-rendering/practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**MarkdownDocument registers each note image under two resource names**](../editor-rendering/map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Make each editor Undo change the text; test it with the event loop running**](../editor-rendering/practice-make-each-undo-step-change-the-editor-text.md) — QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character; undo tests type with wait(0) between keys.
### #qt6
- Open [**Keep text positions, not QTextBlock handles, across document edits**](../editor-rendering/practice-keep-text-positions-not-qtextblock-handles-across-edits.md) — Removing a block separator next to a table frame invalidates a held QTextBlock; MarkdownDocument keeps a position and finds the block again.
- Open [**MarkdownDocument registers each note image under two resource names**](../editor-rendering/map-markdowndocument-registers-images-under-two-resource-names.md) — Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but QTextImageHandler paints ":/id" as qrc:/id; add both.
- Open [**Make each editor Undo change the text; test it with the event loop running**](../editor-rendering/practice-make-each-undo-step-change-the-editor-text.md) — QTextDocument (Qt 6.10) cannot join an edit block to a plain typed character; undo tests type with wait(0) between keys.
### #resources
- Open [**Delete a library resource only when no note can link it**](practice-delete-library-resources-only-when-no-note-can-link-them.md) — Each source refuses when a note or an unconfirmed create may link the resource; sync folders remove <id>.md first.
### #sandbox
- Open [**Run Joplin Desktop offline in Bubblewrap for sync round-trip checks**](practice-run-joplin-desktop-offline-in-bubblewrap.md) — Run Joplin in a no-root Bubblewrap network namespace, start syncs via the DevTools protocol, and expect a sync ~15 s after an edit.
### #testing
- Open [**QML tests load product QML from src at run time**](../qml-testing/map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](../qml-testing/practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](../qml-testing/practice-simulate-file-drops-with-the-harness-dragfiles.md) — QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window.
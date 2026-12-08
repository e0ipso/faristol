---
type: practice
title: Resolve the FileTransfer portal key inside onDropped
description: >-
  Flatpak drops carry host paths plus a portal key; resolve it in onDropped,
  always in the Flatpak, natively only for missing paths.
tags:
  - flatpak
  - drag-and-drop
  - qml
  - dbus
  - testing
kk_schema_version: 3
kk_id: practice-resolve-flatpak-file-drops-inside-ondropped
kk_derived_from: []
kk_relates_to:
  - practice-simulate-file-drops-with-the-harness-dragfiles
kk_depends_on: []
kk_confidence: medium
---
In the Flatpak sandbox, a file dropped from a portal-aware file manager such as Dolphin (`KUrlMimeData::exportUrlsToPortal`) carries host paths in `text/uri-list` that do not exist inside the sandbox, plus a key under `application/vnd.portal.filetransfer`. Qt 6.11 ignores the key, so QML `drop.urls` gives only the host paths. `MarkdownEditor.qml` reads the key in `onDropped` and passes it with `drop.urls` to `Library::resolveDroppedFiles`, which calls `org.freedesktop.portal.FileTransfer.RetrieveFiles` and returns document-portal paths (issue #43).

Resolve the key synchronously inside `onDropped`. The drag source ends the transfer when its drag `QMimeData` is destroyed, so a timer, a deferred call or `attachFile` is too late.

In the Flatpak (`FLATPAK_ID` set), always ask the portal when the drag has a key: a host path can also exist inside the sandbox (for example under `/usr`) and name a different file. Natively, ask only when a dropped `file:` path is missing. Native builds also receive the key, and resolving it there would attach files through `/run/user/<uid>/doc` paths instead of the host paths.

In tests, swap the resolver with `fixture.fakePortal(lib, key, paths)` (it calls the production `Library::setDroppedFileResolver`) and restore it with `fixture.restorePortal(lib)` in `cleanup()`, so no test reaches the real session-bus portal. The Scratchpad has its own `Library` (`library.scratchpad`), so a fake set on `library` does not reach it.

<!-- kk:related:start -->
# Related

- Related: [practice-simulate-file-drops-with-the-harness-dragfiles](qml-testing/practice-simulate-file-drops-with-the-harness-dragfiles.md)
<!-- kk:related:end -->

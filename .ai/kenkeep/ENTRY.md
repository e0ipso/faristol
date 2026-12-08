---
schema_version: 3
nodes_hash: 'sha256:aec9d57f34453f50edc8e6b5f37f9af63152ea05ffde5c85834afc80fb255b16'
node_count: 37
---
# kenkeep

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.

## Branches
- Load [`accessibility/`](nodes/accessibility/index.md) for more information on screen-reader announcements, accessible names, focusable help text and headless Orca checks; read before adding spoken status, accelerators or Orca checks.
- Load [`design-capture/`](nodes/design-capture/index.md) for more information on the native design-capture tool, its fixture library, AT-SPI controls and font strings; read before running or changing docs/tools/design-capture.
- Load [`editor-rendering/`](nodes/editor-rendering/index.md) for more information on the Markdown editor, note rendering paths and QTextDocument edits and undo; read before changing the editor, the reader or note styling.
- Load [`joplin-sync/`](nodes/joplin-sync/index.md) for more information on Joplin sync folder and service formats, resource deletes and offline Joplin round trips; read before writing sync files, deleting resources or testing against Joplin Desktop.
- Load [`qml-testing/`](nodes/qml-testing/index.md) for more information on how QML tests run and the harness helpers for drops, sync IDs, memory and window size; read before writing or debugging a QML test.
- Load [`qml-ui/`](nodes/qml-ui/index.md) for more information on QML and KDE control gotchas for settings, dialogs, combo and spin boxes, drags, focus and the QML JS engine; read before changing QML views or settings.

## Conventions (how we build)
- Open [**Deliver HTTPS upload refusals before closing TLS**](nodes/practice-deliver-https-upload-refusals-before-closing-tls.md) to learn about: Stage uploads before Qt dispatch. On early HTTP 413, send the response, discard a bounded body, then close TLS. #attachments #https #qt #tls
- Open [**QApplication quit does not close the QML main window**](nodes/practice-qapplication-quit-skips-qquickwindow-close-guards.md) to learn about: QApplication's Quit closes only widgets, so Main's onClosing guards never run; DesktopShell closes the window first (issue #40). #qt6 #qml #quit #close #macos

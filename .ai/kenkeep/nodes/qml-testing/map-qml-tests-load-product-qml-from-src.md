---
type: map
title: QML tests load product QML from src at run time
description: >-
  Test QML imports ../src directly, so QML or JS edits need no test rebuild;
  C++ edits and the app binary used by design captures do.
tags:
  - testing
  - qml
  - build
kk_schema_version: 3
kk_id: map-qml-tests-load-product-qml-from-src
kk_derived_from: []
kk_relates_to:
  - practice-design-captures-write-qt6-font-strings
kk_depends_on: []
kk_confidence: high
---
The files `tests/tst_*.qml` import product code by relative path, for example `import "../src" as Faristol` and `import "../src/NotebookArtwork.js" as NotebookArtwork`. The test runners load these files at run time, so a change to a `.qml` or `.js` file in `src` takes effect on the next test run without a rebuild.

Rebuild after changing C++. The connected QML runner links `faristol-desktop-library`, which provides the Qt Quick adapters and links the shared `faristol-library` target. Display-free integration tests link `faristol-library` directly and run as `faristol.headless-library` under `QCoreApplication`. See `src/CMakeLists.txt` and `tests/CMakeLists.txt` for the target boundaries.

The app is different from the tests. `qt_add_qml_module` in `src/CMakeLists.txt` compiles the product QML and JS into the `faristol` binary as resources. `docs/tools/design-capture/capture.sh` runs `build/dev/bin/faristol`, so build the dev preset again after any QML or JS edit and before a design capture. If you do not, the capture shows the old QML.

<!-- kk:related:start -->
# Related

- Related: [practice-design-captures-write-qt6-font-strings](../design-capture/practice-design-captures-write-qt6-font-strings.md)
<!-- kk:related:end -->

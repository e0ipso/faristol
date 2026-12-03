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
The files `tests/tst_*.qml` import product code by relative path, for example `import "../src" as Folio` and `import "../src/NotebookArtwork.js" as NotebookArtwork`. The test runners load these files at run time, so a change to a `.qml` or `.js` file in `src` takes effect on the next test run without a rebuild.

C++ sources are different. `folio-connected-tests` compiles `src/Api.cpp`, `src/Library.cpp`, `src/LibrarySource.cpp`, `src/FixtureSource.cpp` and `src/SyncTarget.cpp` into the test executable (see `tests/CMakeLists.txt`). A change to those files needs a rebuild before the QML tests see it.

The app is different from the tests. `qt_add_qml_module` in `src/CMakeLists.txt` compiles the product QML and JS into the `joplin-folio` binary as resources. `docs/tools/design-capture/capture.sh` runs `build/dev/bin/joplin-folio`, so build the dev preset again after any QML or JS edit and before a design capture. If you do not, the capture shows the old QML.

<!-- kk:related:start -->
# Related

- Related: [practice-design-captures-write-qt6-font-strings](../design-capture/practice-design-captures-write-qt6-font-strings.md)
<!-- kk:related:end -->

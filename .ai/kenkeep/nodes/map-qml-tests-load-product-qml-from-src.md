---
type: map
title: QML tests load product QML from src at run time
description: >-
  Test QML imports ../src directly, so QML or JS edits in src need no rebuild;
  C++ edits need a rebuild of the test executables.
tags:
  - testing
  - qml
  - build
kk_schema_version: 3
kk_id: map-qml-tests-load-product-qml-from-src
kk_derived_from: []
kk_relates_to: []
kk_depends_on: []
kk_confidence: high
---
The files `tests/tst_*.qml` import product code by relative path, for example `import "../src" as Folio` and `import "../src/NotebookArtwork.js" as NotebookArtwork`. The test runners load these files at run time, so a change to a `.qml` or `.js` file in `src` takes effect on the next test run without a rebuild.

C++ sources are different. `folio-connected-tests` compiles `src/Api.cpp`, `src/Library.cpp`, `src/LibrarySource.cpp`, `src/FixtureSource.cpp` and `src/SyncTarget.cpp` into the test executable (see `tests/CMakeLists.txt`). A change to those files needs a rebuild before the QML tests see it.

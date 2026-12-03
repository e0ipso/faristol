---
type: practice
title: Bind harness objects to TestCase properties in QML tests
description: >-
  Test QML binds harnessService and harnessFixture to TestCase properties
  service and fixture inside one qmllint unqualified pair.
tags:
  - testing
  - qml
  - qmllint
kk_schema_version: 3
kk_id: practice-bind-harness-objects-to-testcase-properties
kk_derived_from: []
kk_relates_to:
  - map-qml-tests-load-product-qml-from-src
kk_depends_on: []
kk_confidence: high
---
`tests/connectedtest.cpp` exposes the test service and fixture as the context properties `harnessService` and `harnessFixture`. qmllint cannot resolve context properties, so each connected test file reads them only once, at the top of the `TestCase`:

```qml
// qmllint disable unqualified
readonly property var service: harnessService
readonly property var fixture: harnessFixture
// qmllint enable unqualified
```

All other code uses `service` and `fixture`. Code in nested components reaches them through the `TestCase` id. Keep this to one disable/enable pair per file, so the rest of the file stays fully linted.

<!-- kk:related:start -->
# Related

- Related: [map-qml-tests-load-product-qml-from-src](map-qml-tests-load-product-qml-from-src.md)
<!-- kk:related:end -->

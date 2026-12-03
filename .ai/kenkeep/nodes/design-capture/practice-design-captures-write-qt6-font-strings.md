---
type: practice
title: Design captures write Qt 6 font strings and check font weights
description: >-
  Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures
  write 16-field strings and stop unless weights are 400.
tags:
  - design-capture
  - fonts
  - qt6
  - kde
kk_schema_version: 3
kk_id: practice-design-captures-write-qt6-font-strings
kk_derived_from: []
kk_relates_to:
  - map-qml-tests-load-product-qml-from-src
kk_depends_on: []
kk_confidence: high
---
The design capture script in `docs/tools/design-capture` writes desktop fonts as Qt 6 font strings (16 fields). Qt 6 reads the older 10-field form as Qt 5 data and renders weight 400 as Black, so captures made with it show the wrong font weight.

Before each launch, the font probe `docs/tools/design-capture/font-weight.qml` reads the effective desktop and fixed font weights. The script records them in `native-states.tsv` and stops when either weight is not 400 (regular). See `docs/tools/design-capture/README.md`.

<!-- kk:related:start -->
# Related

- Related: [map-qml-tests-load-product-qml-from-src](../qml-testing/map-qml-tests-load-product-qml-from-src.md)
<!-- kk:related:end -->

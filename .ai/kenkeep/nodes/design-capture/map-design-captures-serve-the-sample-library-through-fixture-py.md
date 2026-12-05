---
type: map
title: Design captures serve src/Sample.js through fixture.py
description: >-
  Library captures run fixture.py library over loopback and seed covers as
  NotebookCovers in a private profile; Faristol ships no sample library.
tags:
  - design-capture
  - fixtures
  - testing
kk_schema_version: 3
kk_id: map-design-captures-serve-the-sample-library-through-fixture-py
kk_derived_from: []
kk_relates_to:
  - map-design-captures-press-controls-by-atspi-name
kk_depends_on: []
kk_confidence: high
---
`src/Sample.js` holds the sample notebooks, notes and covers. Faristol does not read it at run time; the QML tests and `docs/tools/design-capture/fixture.py` do. Faristol never reads or writes the legacy `SampleLibrary` settings category.

`docs/tools/design-capture/capture.sh` runs `fixture.py library` to serve `src/Sample.js` as a read-only loopback Joplin API (the port is the first stdout line), and `fixture.py search` for the search mockup's tree. Before the library captures, `fixture.py covers` writes the sample covers as `[NotebookCovers]` settings in the private profile, as the cover picker stores them. The search captures start from a clean profile with no stored covers.

To show new sample content in captures, change `src/Sample.js`, not the product.

<!-- kk:related:start -->
# Related

- Related: [map-design-captures-press-controls-by-atspi-name](map-design-captures-press-controls-by-atspi-name.md)
<!-- kk:related:end -->

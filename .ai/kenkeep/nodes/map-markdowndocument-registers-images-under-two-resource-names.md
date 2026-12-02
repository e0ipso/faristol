---
type: map
title: MarkdownDocument registers each note image under two resource names
description: >-
  Qt Quick sizes a TextEdit image by its name resolved against baseUrl, but
  QTextImageHandler paints ":/id" as qrc:/id; add both.
tags:
  - cpp
  - qt6
  - qtextdocument
  - images
  - editor
kk_schema_version: 3
kk_id: map-markdowndocument-registers-images-under-two-resource-names
kk_derived_from: []
kk_relates_to:
  - map-notestyle-is-the-single-note-content-stylesheet
kk_depends_on: []
kk_confidence: high
---
Note images use names such as `:/<resource id>`. In a `TextEdit`, Qt Quick sizes an image by its name resolved against the document's `baseUrl()`, which the `TextEdit` sets, but `QTextImageHandler` paints it by the raw name with `:/` read as `qrc:/`.

`addPicture()` in `src/MarkdownDocument.cpp` therefore adds the picture with `QTextDocument::addResource` twice: under `baseUrl().resolved(href)` and under `qrc` + `href`. Use it for every image added to a note document; one name alone gives an image with the wrong size or no picture.

<!-- kk:related:start -->
# Related

- Related: [map-notestyle-is-the-single-note-content-stylesheet](map-notestyle-is-the-single-note-content-stylesheet.md)
<!-- kk:related:end -->

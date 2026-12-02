---
type: practice
title: Read and write stored Folio settings with value() and setValue()
description: >-
  Stored preferences use Settings value()/setValue(); declared Settings
  properties write defaults back and erase stored values.
tags:
  - settings
  - qml
  - persistence
kk_schema_version: 3
kk_id: practice-read-and-write-folio-settings-explicitly
kk_derived_from: []
kk_relates_to: []
kk_depends_on: []
kk_confidence: high
---
`src/Main.qml` keeps stored user preferences, such as the `Connection` and `Window` categories, in `Settings` objects that have no declared properties. The code reads each key with `value()` and writes it with `setValue()`.

Do not declare `Settings` properties for these values. A declared property writes every default back when one key is missing, and this erased stored values: a stored port was written back as 0.

QtCore `Settings` has no method that removes a key. To clear a stored value, write an empty value with `setValue(key, "")` and make the reader treat an empty value as not set. The per-notebook covers in the `NotebookCovers` category work this way.

---
type: practice
title: Measure streaming memory with a peak-resident reset and sparse files
description: >-
  Tests call fixture.resetPeakMemory() (clear_refs 5) and peakMemory() (VmHWM);
  large attachments are sparse, zero-padded fixture files.
tags:
  - testing
  - memory
  - linux
  - attachments
kk_schema_version: 3
kk_id: practice-measure-streaming-memory-with-peak-resident-reset
kk_derived_from: []
kk_relates_to:
  - practice-simulate-file-drops-with-the-harness-dragfiles
kk_depends_on: []
kk_confidence: high
---
To prove that a large attachment streams instead of loading into memory, `tests/connectedtest.cpp` writes `5` to `/proc/self/clear_refs` in `resetPeakMemory()` (returns resident KiB, or -1) and reads `VmHWM` in `peakMemory()`. A test takes `peakMemory() - resident` as the growth. This works on Linux only.

The large files are a fixture attachment followed by zeros, written as sparse files so they take almost no disk space. A zero-padded WebM still plays. See the uses in `tests/tst_connected.qml` and `tests/tst_sync_folder.qml`.

<!-- kk:related:start -->
# Related

- Related: [practice-simulate-file-drops-with-the-harness-dragfiles](practice-simulate-file-drops-with-the-harness-dragfiles.md)
<!-- kk:related:end -->

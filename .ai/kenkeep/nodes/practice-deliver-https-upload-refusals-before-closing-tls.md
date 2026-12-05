---
type: practice
title: Deliver HTTPS upload refusals before closing TLS
description: >-
  Stage uploads before Qt dispatch. On early HTTP 413, send the response,
  discard a bounded body, then close TLS.
tags:
  - attachments
  - https
  - qt
  - tls
kk_schema_version: 3
kk_id: practice-deliver-https-upload-refusals-before-closing-tls
kk_derived_from: []
kk_relates_to:
  - practice-measure-streaming-memory-with-peak-resident-reset
kk_depends_on: []
kk_confidence: high
---
`src/FaristolAttachmentIngress.cpp` stages HTTP/1.1 multipart attachment uploads in a temporary file before Qt HTTP Server dispatches a bodyless request. This bounds memory while retaining the headers needed for authorization and write preconditions. The file cap is `LibrarySource::maxResourceSize` (32 MiB).

On an early HTTP 413, write the response before closing TLS. Some clients finish sending their body before reading the response, so the ingress discards in-flight bytes as the response goes out. It stops parsing requests and bounds the discard by both five seconds and at most the file cap plus one 64 KiB block.

Put `Connection: close` on the staged request. Qt HTTP Server 6.11 and later derive the response header from it. `src/FaristolServer.cpp` adds the response header explicitly only on Qt versions below 6.11. `httpsAttachments()` in `tests/apicreatetest.cpp` checks the 413, the exact `Connection` value of `close`, the unchanged note revision, and a successful authenticated upload after the refusal.

<!-- kk:related:start -->
# Related

- Related: [practice-measure-streaming-memory-with-peak-resident-reset](qml-testing/practice-measure-streaming-memory-with-peak-resident-reset.md)
<!-- kk:related:end -->

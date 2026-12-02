# Fixture attachments

These files are the Joplin resources that the sample library and the test
fixtures attach to notes. `generate.py` made all of them from scratch; no
file contains third-party content. They are dedicated to the public domain
under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/).

| File | Resource ID | Type |
| --- | --- | --- |
| `whiteboard.png` | `a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1` | Image, 96 × 64 |
| `desktop-tour.webm` | `b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2b2` | Video, VP8, 1 s |
| `warranty.pdf` | `c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3c3` | PDF, one page |
| `inventory.odt` | `d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4d4` | OpenDocument text |

`attachments.json` holds the resource metadata. The loopback test server in
`tests/connectedtest.cpp` and the design-capture fixture read it, serve the
metadata at `GET /resources/<id>` and the bytes at `GET /resources/<id>/file`.
`src/Sample.js` links the same IDs from its notes. `src/CMakeLists.txt` compiles
`attachments.json` and all four files into the program and the connected tests, so
the sample library shows the image (JOPL-0128), plays the video and opens the
PDF and the document (JOPL-0129). Keep the IDs stable.

To change a file, edit `generate.py` and run it. It needs ImageMagick for the
PNG and FFmpeg with libvpx for the WebM. Repeated runs with the same tools give the same bytes.

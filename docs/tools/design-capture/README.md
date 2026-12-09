# Capture the native design matrix

Build Faristol from a clean checkout with the development preset. Run these
commands from the repository root on Linux with Qt's KDE platform plugin,
Breeze, KWin X11, DejaVu Sans and DejaVu Sans Mono. The capture uses Bash,
Python 3.9+, Xvfb with `xvfb-run` and `xauth`, `dbus-run-session`,
`kwriteconfig6`, `qtpaths6`, Qt's `qmltestrunner` with Kirigami, Fontconfig,
`xdpyinfo`, `xprop`, `xwininfo`, `xte` from xautomation, ImageMagick,
`at-spi-bus-launcher` from at-spi2-core, and PyGObject with the Atspi 2.0
typelib. Firefox renders the local HTML references.

```sh
cmake --preset dev
cmake --build --preset dev --parallel
capture_dir="$(mktemp -d)/matrix"
bash docs/tools/design-capture/capture.sh "$capture_dir"
python3 docs/tools/design-capture/references.py "$capture_dir"
```

The native command starts KWin on a private 1600 × 1000 Xvfb display at
96 DPI with an isolated D-Bus session and temporary HOME and XDG directories.
It uses XCB, Breeze controls, Breeze icons, UTC and scale 1. It closes the
apps and removes the private preferences and fixture on exit. Keep the
matrix directory with the review. Run both commands into a fresh matrix
directory for each revision and record the commit before building.

## States and references

| Native capture | State | Reference |
| --- | --- | --- |
| `shelf-light.png`, `shelf-dark.png` | Open **Gate a video**, then return home. The six fixture covers and **Resume · Gate a video** appear in each scheme. | **Library.png**, **Library dark.png** |
| `bravo-dark.png` | In Breeze Dark, open **Gate a video** and go up to **Work › Bravo**. The sidebar shows the dark Bravo banner, Procedures, Tickets and Project handoff. | **Sidebar mockup.html** in its dark scheme (`sidebar-bravo-dark.png`) |
| `bravo.png` | Go up from Procedures to **Work › Bravo**. Procedures and Tickets are children. Project handoff is a direct note. | **Sidebar mockup.html** for the persistent sidebar, **Notebook hierarchy.png** for the right-hand shelf |
| `reader.png`, `editor.png` | Open **Gate a video** in Procedures and press F2 to capture the unchanged Markdown draft. Cancel the draft after capture. | **Notebook.png** and the Procedures state of **Sidebar mockup.html**. Compare the editor's title scale, content column and sidebar with the reader. |
| `search-wide.png`, `search-wide-dark.png` | Search `gate` and preview the first hit, **Gate a video**, in Breeze Light and in Breeze Dark. Notes has two title hits and one body hit. Notebooks has **Release gates**. | **Search mockup.html** seeded with `gate` at 1240 px, in its light and dark schemes (`search-wide.png`, `search-wide-dark.png`) |
| `import-file.png`, `import-file-chosen.png`, `import-notebook.png`, `import-review.png`, and the same names with `-dark` | From the library shelf, in Breeze Light and in Breeze Dark, press Ctrl+I. Capture step 1 with its placeholder, choose `gate-a-video.md` by its path in the file dialog, then capture step 1 with the file summary, the notebook tree of step 2 and the review form of step 3. Escape closes the wizard without importing. | KDE assistant layout (KAssistantDialog, Plasma Welcome footer): heading, step indicator, Back at the left, Cancel and the default button at the right. Step 1 shows a Kirigami placeholder, then the file's icon, name, path and size. Step 2 shows a framed tree. Step 3 shows a form and a framed preview that differs from the dialog in both schemes. |
| `first-run.png` | The fresh light profile before it connects to the fixture: **Open your Joplin notes** with **Choose sync folder…**, **Start a new library…** and **Connect to Joplin service**. | README screenshot |
| `image-note.png`, `image-editor.png`, `image-note-dark.png` | Search `planning session` and open **Whiteboard photo** in Digital Setup; press F2 for the unchanged draft, then Escape. The dark session opens the same note. | README screenshots |
| `attachments.png` | Search `Keep these together` and open **Warranty papers** in Personal: a PDF and an OpenDocument attachment card. | README screenshot |
| `search.png` | Search `layout` in the library fixture: **Desktop tour recording** with its video preview. | README screenshot |
| `reader-narrow.png`, `reader-narrow-sidebar.png`, `editor-narrow.png` | At 720 px with 16 pt DejaVu Sans and 14 pt DejaVu Sans Mono, open **Gate a video** in Procedures. The note has the whole width. F9 opens the sidebar over the note; Escape closes it, and F2 captures the unchanged draft at the whole width. | **Notebook.png** for the note column; the narrow layout has no mockup (JOPL-0203) |
| `search-narrow-results.png`, `search-narrow-preview.png`, `search-narrow-return.png` | At 720 px with 16 pt DejaVu Sans and 14 pt DejaVu Sans Mono, show the results, Tab past **Clear search** to **Preview**, press Space, then press Space on **Results** to return. The query and selected note persist. | **Search mockup.html** at 720 px for the matched viewport and at 540 px for the separate results and preview states |

Every capture connects Faristol to a loopback fixture, as a user connects to
the Joplin service. Faristol has no built-in sample library, so the captures
bring their own data. [The fixture](fixture.py) runs in two modes on a
random loopback port:

- `library` serves the notebooks and notes of
  [src/Sample.js](../../../src/Sample.js), the rows that the QML tests
  inject. The shelf, reader, editor and Bravo captures use it. Joplin
  folders have no cover, so before these captures the script writes the six
  fixture covers from `fixture.py covers` to the private profile as stored
  cover choices, the same settings that Faristol's cover picker writes.
- `search` serves the search mockup's notebook tree and four notes. The
  search captures use it, from a profile with no stored covers. Its `gate`
  query matches **Gate a video**, **Gate a release**, **Publishing
  checklist** and **Release gates**.

Both modes have three notes with attachments: **Whiteboard photo** embeds
an image, **Desktop tour recording** links a video, and **Warranty
papers** attaches a PDF and an OpenDocument text. The fixture serves their
metadata at `/resources/<id>` and their bytes at `/resources/<id>/file`
from [tests/data/attachments](../../../tests/data/attachments/README.md).
The search mode uses the same Procedures ID and note body as
the library mode. The script opens the connection dialog by pressing **Connect
Joplin** through the accessibility tree, with
[the Orca check's AT-SPI helper](../orca-check/atspi.py), so new toolbar
actions do not change its target. It stops with
`connection-diagnostic.png` if the dialog does not open. The app connects
with a disposable token after the script reads the fixture port back from
the dialog's **Local port** field.

A fresh profile opens on Faristol's first-run page. The script checks through
AT-SPI that the page shows **Open your Joplin notes** before it connects.
Before each screenshot it checks that the page has gone. If the page still
shows, the script saves `<capture>-first-run.png` and stops with a nonzero
exit status.

## Review a capture

Compare the PNGs at 100% in pairs using the state table. Faristol's light
desktop and fixed fonts are both 10 pt for the 1240 × 812 content captures.
All native images exclude the title bar and window borders. The reference
command crops the 28 px title bar from the tracked 1240 × 840 PNGs and
renders the HTML in headless Firefox at scale 1, in the light scheme and,
for `sidebar-bravo-dark.png` and `search-wide-dark.png`, in the mockups'
dark scheme. The HTML has its own fixed
workspace height and switches to one pane at 540 px. Compare the 720 px
frames for the same width, then the 540 px frames for the narrow
interaction. Avoid stretching one image to match the other.

Check Resume and the six cover palettes in both shelves. Compare the
Bravo sidebar and child shelf with both branch references. Check the note
title, column width, date, and code/table hierarchy in the reader, and
compare the editor's title and column with the same reader. In search,
check both group headings, matching text, the selected row, its path and
preview, and the separate narrow states including the returned selection.
Compare KDE palette and focus colors within the same scheme.

The logs and `native-states.tsv` record the fixture, Qt and KWin versions,
font settings, DPI, scale, viewport dimensions and source hashes. The
script writes the fonts as Qt 6 font strings. Qt 6 reads the older
10-field form as Qt 5 data and renders weight 400 as Black. Before each
launch, [the font probe](font-weight.qml) reads the effective desktop and
fixed font weights. The script records them in `native-states.tsv` and
stops if either weight is not 400 (regular).
`reference/states.tsv` records each local reference and its framing. Use
the logs to diagnose capture failures. Keep the images and metadata with
the review evidence outside the checkout.

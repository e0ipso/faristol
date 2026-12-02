# KDE compatibility acceptance

All three JOPL-0019 criteria passed on 1 December 2026 with Folio built
from `3734035a1a339786b3646700c95b906ccfa13402`. The test used the sample
library, Qt 6.10.2, KDE Frameworks 6.24.0, Plasma Workspace 6.6.6, and Plasma
Integration and Breeze 6.6.5.

## Setup

Build with `cmake --preset dev` and `cmake --build --preset dev --parallel 4`.
Run `build/dev/bin/joplin-folio` with private HOME and XDG directories, a
private D-Bus session, and a 1600 × 1000 Xvfb display at 96 DPI. Use XCB,
`QT_QPA_PLATFORMTHEME=kde`, and the `org.kde.desktop` Qt Quick Controls style
with Breeze. Start with Breeze Light, the Breeze icon theme, and DejaVu Sans
and DejaVu Sans Mono at 10 pt. The run used XTest for input and a read-only Qt
observer for screenshots, control state and palette roles. KDE settings tools
supplied the palette, fonts and icons.

In the sample notebook **Receptes**, create **Folio theme proof** with the
paragraph `Theme proof [KDE documentation](https://kde.org)` followed by a
fenced code block containing `code proof`. Add **Zulu proof companion** with
the body `Additional proof.` so the result list shows both selected and
unselected matches for `proof`. Keep **Folio theme proof** selected.

## 1. Live schemes and accent

Apply Breeze Dark, then Folio High Contrast with `plasma-apply-colorscheme`.
To recreate the custom scheme, copy Breeze Dark into the private
`$XDG_DATA_HOME/color-schemes/FolioHighContrast.colors` and name it Folio High
Contrast. Set Window, View, and Button backgrounds to `#101010`, `#000000`,
and `#262626` respectively. Give all three white normal text, `#ababab`
inactive text, `#76d9ff` links, `#ffe77b` active text, and `#ffe035` focus
and hover decoration. Set Selection to black on `#ffe035`. Run
`plasma-apply-colorscheme --accent-color '#a94ed6'`, then, once the new
Selection entry is written to `kdeglobals`, emit
`org.kde.KGlobalSettings.notifyChange(int32 0, int32 0)` on the private bus.

Inspect the open preview after each change. Press Enter to inspect the reader
and sidebar, F2 to inspect the editor, and Escape twice to inspect the shelf.
Return to the same selected note before the next change. The preview kept its
selection and updated in place. The visible shelf and sidebar used Window
colors, while the reader, editor and preview used View colors. PID 2670467
stayed the same for the full matrix and the font, icon and keyboard checks.

| KDE setting | Window | View | Selection text and background | Preview link | Search field focus |
| --- | --- | --- | --- | --- | --- |
| Breeze Light | `#eff0f1` | `#ffffff` | `#ffffff` on `#3daee9` | `#2980b9` | `#3daee9` |
| Breeze Dark | `#202326` | `#141618` | `#fcfcfc` on `#3daee9` | `#1d99f3` | `#3daee9` |
| Folio High Contrast | `#101010` | `#000000` | `#000000` on `#ffe035` | `#76d9ff` | `#ffe035` |
| Purple accent | `#101010` | `#000000` | `#ffffff` on `#763695` | `#d9c0ec` | `#a94ed6` |

## 2. Focus, contrast and artwork

The search field showed its KDE focus outline in all four settings. Reader
and preview links used the current link color. A separate replay scrolled
the preview to 300 px and confirmed that the rendered link changed color
while the scroll position, selected note and link target persisted.

Drag-select text in the reader, then select the Markdown with Ctrl+A in the
editor. The reader, editor and selected result used the Selection pair.
In run order, the selected text contrast was 2.49:1, 2.43:1, 15.97:1 and
7.69:1. Matches stayed distinguishable in the captures by bold underlining,
with the active-text color in unselected rows and selected-text color in the
selected row. Breeze Light's unselected match had 2.18:1 color contrast with
its row. In the unchanged draft, Save was disabled and visibly dimmer than
Cancel in all four settings.

Receptes kept its chevron motif, number 8, and paper, ink and spot colors.
The shelf cover, sidebar jacket and preview swatch each kept the same
artwork pixel hash across the four settings. That run predates JOPL-0125.

Since JOPL-0125, a dark color scheme selects a dimmed variant of each cover
palette. Folio reads the scheme from Qt's color scheme style hint, which the
KDE platform theme reports as dark for Breeze Dark and Folio High Contrast,
so the purple accent setting is dark too. The dark paper is each light paper
channel scaled to 75.5%, which matches `docs/design/Library dark.png`. The
ink darkens only as far as 4.5:1 contrast on that paper needs. The motif,
number and spot color stay the same, so a notebook keeps one identity. Only
Breeze Light shows the light paper and ink. The shelf cover, sidebar jacket
and preview swatch use the same variant in each setting.

## 3. Fonts, icons and keyboard at 720 px

While the preview is open, set the desktop font to DejaVu Sans 16 pt and
the fixed font to DejaVu Sans Mono 14 pt in the private `kdeglobals`. Emit
`org.kde.KDEPlatformTheme.refreshFonts` on the private bus. The search
field and preview paragraph grew from 10 to 16 pt, the code grew to 14 pt,
and the preview heading grew from 70 to 114 px without changing the selected
result.

Resize Folio to 720 × 660. With Ctrl+K, search `fi`. Down and Up move the
selection. Tab to **Preview**, then press Space. **Results** immediately
shows a focus outline. Its capture had the same 306 purple outline pixels
as after Tab and Shift+Tab. Press Space to return to the same query and
result with the field focused. Search `proof`, select **Folio theme proof**,
press Enter, then F2, and append `Saved by keyboard` to the body.

With the draft still open, switch from Breeze to Humanity using
`plasma-changeicons Humanity`. On the private bus, send
`org.kde.KGlobalSettings.notifyChange(int32 4, int32 0)` and
`org.kde.KIconLoader.iconChanged(int32 0)`. The visible Save crop changed by
457 pixels, and the draft kept its focus and selected word. Save used 16 pt
and the Markdown field used 14 pt. Ctrl+S returned to the reader with the
updated body and the same note ID. Alt+Up returned to the library.

## Evidence

Configure and build exited 0 on Sift attempt `event.W7uu9LBOz8`. The broad
private session exited 0 with 57 passing checks. Fresh replays of JOPL-0029
through JOPL-0032 exited 0 with 9 link, 4 focus, 3 font and 5 icon checks.
Both exercised the same dev executable. The retained fixture scripts, D-Bus
traces, captures and logs are under `/tmp/joplin-kde-final.MxmwR4N4/`.
[Configure receipt](/tmp/sift-check-evidence/check.eNGCrbLTep/evidence.md),
[build receipt](/tmp/sift-check-evidence/check.gkQYO1edxi/evidence.md),
[matrix log](/tmp/joplin-kde-final.MxmwR4N4/acceptance/live.log),
[focused replay log](/tmp/joplin-kde-final.MxmwR4N4/targeted/replay.log).

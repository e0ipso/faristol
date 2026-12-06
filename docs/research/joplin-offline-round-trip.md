# Joplin Desktop offline round-trip acceptance

On 1 December 2026, the connected smoke check and all five JOPL-0016 release
scenarios passed with Joplin Desktop 3.7.24 on Linux x86-64.

## Setup

- Faristol was built from `188b859091a750d46c6125692f20f1c2c5350a8d` with
  `cmake --preset dev` and `cmake --build --preset dev --parallel`. The tested
  executable matched the build byte for byte.
- Joplin ran from the extracted x86-64 AppImage with an explicit disposable
  `--profile`. The executed package identified itself as version 3.7.24. The
  AppImage SHA-256 matched the published digest
  `64d544b8c865b53d975d1cc9438300465be860dfd9b6c7d4bb6f66a9f3777584`.
  [Official v3.7.24 release](https://github.com/laurent22/joplin/releases/tag/v3.7.24)
- Joplin, Faristol and the UI driver shared a Bubblewrap network and PID namespace.
  The only interface was loopback, both route tables were empty, and the Web
  Clipper returned `JoplinClipperServer` at `127.0.0.1:41184/ping`. The run used
  a private Xvfb display and D-Bus session, a temporary home and XDG directories,
  and Faristol's 1240 × 812 wide layout.
- The live Data API seeded `Work › Bravo › Procedures` and its sibling
  `Tickets`. The fixtures included the [sample procedure](../../src/Sample.js),
  a link destination in Tickets, separate recovery notes, and a fidelity note.
  Faristol connected to `127.0.0.1:41185`, where a local proxy forwarded requests
  to the real clipper. Fresh reads for comparison went directly to port 41184.

## Connected smoke check

Search for **Connected smoke**, then open it in Faristol. The reader displayed the
rendered Markdown and the date of the stored version, 1 December 2026. Press
F2, append `Confirmed from Faristol.`, then press Ctrl+S. Faristol returned to the
reader. A fresh clipper read matched the title, notebook and exact body, and
the version timestamp advanced. This covers the real Desktop open/edit/save
smoke outstanding from JOPL-0020.

## Release scenarios

### 1. Create, edit and reopen

In Procedures, press Ctrl+N, enter the title **Created in Faristol**, and add a
body with the Markdown link `[Open internal link target](:/<fixture-note-id>)`.
Save, press F2, change the title to **Edited in Faristol** and change the first
sentence to `Second edition from Faristol.`. Save again. Verify both versions
through the clipper. They shared the same note ID and notebook, and the second
version matched the expected title, body and link exactly. The link opened its
destination in Faristol under Tickets.

In Joplin Desktop, use Ctrl+P to reopen **Edited in Faristol**. Desktop showed
the same title, body and link under the selected Procedures notebook. Ctrl+click
on the link opened the expected destination and displayed its fixture text.
The **Open in Joplin** button did not visibly switch to Desktop in the private
session. The Desktop reopen in this check used its own note picker.

### 2. Search, copy and correct the procedure

Press Ctrl+K in Faristol and enter `set the MPX fields manually`, a phrase in
the body of **Gate a video**. The search returned one note and its preview
showed `Work › Bravo › Procedures`. Open the result and use **Copy code** on
the first shell block. The clipboard matched `ddev druxh @bravo.ddev core-cli`
byte for byte, with no trailing newline.

In the Markdown editor, correct `druxh` to `drush` and save. Reopen
**Gate a video** in Joplin Desktop, where the corrected command appeared in
the procedure. An exact-body comparison verified the single replacement on
the original note ID in Procedures.

### 3. Interrupt and retry a save

Open **Interrupted write fixture** in Faristol, press F2 and replace the body.
Arm the proxy before pressing Ctrl+S. For that note only, the proxy forwards
the version preflight GET to Desktop and then closes the connection on the PUT
before forwarding it. It also drops the subsequent confirmation reads.

The preflight returned HTTP 200. Faristol displayed “Joplin did not confirm the
save. Check the note in Joplin before retrying.” The draft stayed in the editor
and copying it recovered the exact draft. A direct clipper read found the
original version and body. Disarm the proxy and press Ctrl+S in the same
editor. Desktop returned HTTP 200 on the retry PUT, Faristol returned to the
reader, and a direct read matched the recovered body and a newer version.
This exercised a dropped request before commit. A reply lost after commit
remains outside this scenario.

### 4. Recover a draft after a version conflict

Open **Preflight conflict fixture** in Faristol and leave a modified draft open.
Open the same fixture in Joplin Desktop, replace its body with
`Newer edition saved through Joplin Desktop.`, and wait for a direct clipper
read to show the newer timestamp and body. Return to Faristol and press Ctrl+S.

Faristol displayed “This note changed in Joplin. Copy your draft before reopening
the note.” The proxy recorded the preflight GET and no PUT. Copy the draft
from the still-open editor and verify the clipboard matches it exactly. Then
discard it, switch away, and reopen the note in Faristol. The reader displayed
Desktop's newer body.

**Release limitation.** The version preflight GET and the PUT are separate
requests. Faristol's PUT has no version condition. A Joplin edit that lands
after a successful preflight and before the PUT can still be overwritten.

### 5. Preserve tags, attachment and plugin markup

Seed a note with tags `fixture-alpha` and `fixture-beta`, a
`faristol-fixture.txt` resource link, a fenced Mermaid block, and meaningful
whitespace. Open it in Faristol, press F2, change only its title to
**Fidelity fixture retitled**, and save. The proxy recorded a PUT containing
only `title`.

Reopen the note from the Procedures list in Joplin Desktop. It displayed both
tag chips, the attachment link and the Mermaid source. Direct clipper reads
before and after the edit matched the exact original body bytes, resource ID,
attachment bytes and tag set. The body SHA-256 was
`b3d0796f38a2dde571749b7bf22eff181ec73e771eba8e278a42be6c546df867`.
The attachment SHA-256 was
`e0b5d864f2b8e8fd589ea736712a51621d9d64f05dbe2534470e51a94eb11af0`.

## Evidence and cleanup

The run retained `live.log`, `fault.log` and 13 fixture-only screenshots
outside the checkout. The screenshots cover the connected reader and date,
both sides of the create/edit round trip, the link destination, the search
preview and corrected procedure, both recovery cases, and the retitled fixture
in Desktop. Logs omit credentials and request URLs with query strings. The
private session exited and the disposable profile, temporary home, raw app
logs and extracted AppImage were removed.

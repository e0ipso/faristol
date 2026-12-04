# Large library budgets

Folio must stay responsive with a very large Joplin library ([PRD.md](../../PRD.md),
requirement 7, Large libraries). This page records the budgets, the benchmark that measures
them, and the baseline on `main`. The scale tickets JOPL-0208 to JOPL-0212 use this benchmark
to show their progress. Change a budget only with the product owner.

## Budgets

| Budget | Limit |
| --- | --- |
| First shelf paint, warm file cache | within 1 s of the start |
| Progress shown, cold file cache | within 200 ms of the start |
| GUI-thread stall while a search query and its visible results settle | no stall above 100 ms |
| GUI-thread stall during scrolling or switching notebooks | no stall above 50 ms |
| GUI-thread stall during load | no stall above 200 ms (JOPL-0229) |
| Steady resident memory with the 100,000-note library open | below 400 MB |
| First page of search results, warm search index | within 200 ms |

Historical results retain the budgets in effect when they were recorded.

## The library

`tests/bench/generate_library.py` writes a disposable File system sync target. The same seed and
scale always give the same bytes. At scale 1 (the default) the library has:

- 100,000 notes in 5,000 notebooks, up to 8 levels deep. The largest notebook has no
  sub-notebooks and holds 2% of the notes.
- 2 GB of Markdown. Note sizes have a long tail (a Pareto distribution) up to 5 MB, and one
  note is exactly 5 MB.
- 20,000 resources with their blobs in `.resource/`, 500 tags, and a tag on about half the
  notes.
- 1% encrypted notes, 0.5% of the leaf notebooks encrypted, and 0.5% conflict copies.

`--scale` makes a smaller library with the same shape. The largest note stays 5 MB. The script
writes only into a new or empty directory, and it refuses a directory inside a Joplin profile.
Next to the `sync` folder it writes `manifest.json`, with the counts, the five search queries,
the largest notebook and the 5 MB note.

## The benchmark

`tests/bench/run-large-library.sh` makes a new temporary directory, generates the library in it,
reads every file once so the file cache is warm, runs the benchmark, and deletes the directory.
The benchmark is `tests/bench/tst_large_library.qml`, run by the `folio-large-library-bench`
harness (`tests/bench/largelibrarybench.cpp`). The harness keeps Folio's settings in the
temporary directory and sends every network request to a closed local port.

The benchmark opens Folio's main window offscreen on a 1920 x 1080 screen, with the software
renderer and the basic render loop, so every frame is drawn on the GUI thread. It opens the
window as the app does, through `WindowStartup` (JOPL-0229): a small progress window shows at
once, and after its first frame the main window builds between event loop turns. Creating the
main window's objects is one step of about 0.13 s; its bindings and completion follow in
slices of about 10 ms. It then measures:

1. Load: the first frame with the progress window, the loading status or the shelf, the first
   shelf frame, the library ready signal, and the time until the window has built every search
   entry. It also measures the longest GUI-thread stall in that time, the growth of the peak
   resident memory, and the resident memory after 3 s idle.
2. Search: the first frame of results for each of the queries `meeting`, `invoice`, `recipe`,
   `travel` and `lighthouse`, the longest stall, and the longest stall while it scrolls the
   results to the end.
3. Notebooks: the time to open the largest notebook, the longest stall, and the longest stall
   while it scrolls the notebook's note list in the sidebar.
4. The 5 MB note: the time and the longest stall to open it, to start editing it, and to type
   one character.

A stall is the longest time in which a 5 ms timer on the GUI thread did not run. Each result
prints as soon as it is measured, with its budget, as PASS, FAIL or INFO (no budget). A summary
follows at the end. The benchmark exits nonzero when a budget fails or a step does not finish
within `FOLIO_BENCH_STEP_LIMIT` seconds (default 1800).

Limits of the method:

- The benchmark cannot empty the file cache, because that needs root. It checks the 200 ms
  progress budget with a warm cache, so a pass there does not prove the cold-cache budget.
- The app compiles its QML ahead of time. The harness compiles `src/Main.qml` at run time, so it
  opens and closes one main window and one progress window before it measures. The first
  measured main window still takes about 0.6 s of GUI-thread work to build, spread over slices.
- Times count from the start of `WindowStartup`, not from the start of the process.

## Running it

```sh
cmake --build --preset dev --parallel 2
# The dev test preset excludes the "benchmark" label; run it by label.
ctest --test-dir build/dev -L benchmark --output-on-failure
# A smaller library: 0.2 is 20,000 notes and 400 MB.
FOLIO_BENCH_SCALE=0.2 ctest --test-dir build/dev -L benchmark --output-on-failure
# Or directly, with a scale and a seed:
sh tests/bench/run-large-library.sh build/dev/tests/folio-large-library-bench 0.2 207
```

On a shared machine, limit its memory, for example with
`systemd-run --user --scope -p MemoryMax=3G --quiet -- ...`.

## Baseline on main

Run on 3 December 2026 at `2fee0d33e18f75a47999f74fbe7f733276b97dff` (the benchmark adds no
product code), Qt 6.10.2, on a shared 8-core laptop with 15 GB of RAM. Each run had a 3 GB memory
limit (`systemd-run --user --scope -p MemoryMax=3G`) and seed 207. Generating the full library
took 29 s and 2.5 GB of disk.

| Result | Scale 1 (100,000 notes, 1,981 MB) | Scale 0.2 (20,000 notes, 397 MB) | Scale 0.002 (200 notes, 5 MB) | Budget |
| --- | --- | --- | --- | --- |
| Progress or shelf shown | 666 ms, FAIL | 678 ms, FAIL | 727 ms, FAIL | 200 ms |
| First shelf paint | not reached | 9,625 ms, FAIL | 822 ms, pass | 1 s |
| Library ready | not reached | 7,396 ms | 793 ms | none |
| Search index ready | not reached | not reached | 18,733 ms | none |
| Longest GUI stall during load | not reached | not reached | 17,713 ms, FAIL | 50 ms |
| Peak memory growth during load | not reached | not reached | 2,565 MB | none |
| Steady resident memory | not reached | not reached | 1,051 MB, FAIL | 400 MB |
| Search, scrolling, notebooks, the 5 MB note | not reached | not reached | not reached | see above |
| End of the run | killed for memory during load | killed for memory after the library arrived | killed for memory during search | |

The system killed each run when it went over the 3 GB limit (`oom-kill` in the user journal).
Every run fails the budgets today. What the runs show:

- At full scale the process went over 3 GB before the library reached the window, while the
  worker read the folder. The source keeps every note body in memory (`SyncFolderSource::scan` in
  `src/SyncFolderSource.cpp`), and 2 GB of UTF-8 is about 4 GB as `QString`.
- At scale 0.2 the library arrived after 7.4 s and the shelf after 9.6 s. Memory then went over
  3 GB before the search index was ready. The benchmark did not find which step used it.
- Even 200 notes with one 5 MB note stall the window for 17.7 s and use 2.6 GB at the peak. The
  stall ends when the window has built every search entry. The likely cause is that the window
  builds each entry in QML, and `foldSearchText` in `src/Main.qml` folds a body one character
  at a time. The entry queue (JOPL-0205) cannot split one entry. A profile has not confirmed
  this yet.
- The progress budget fails at every scale, because building the main window takes about
  0.6 s before the first frame.

A trial run on a hand-trimmed copy of the 200-note library, with no note above 15 KB, reached
every step: the search pages took 138 to 209 ms, the longest search stall was 209 ms, and
opening a notebook stalled for 97 ms. That run only checked the benchmark itself and is not a
baseline.

## Repeat at scale 0.002

On 4 December 2026, three isolated runs at `acfe9d2e629fb04308cd71fd058de9dba87dde6a`
used the dev build with Qt 6.10.2. Every run used scale `0.002`, seed `207`, and the same
offscreen KDE controls and software rendering as the Wave 17 reference. The runner generated a
fresh 200-note, 10-notebook fixture with 40 resources and a 5 MB note for each run. Both starts
had a warm OS file cache and warmed QML. The first start had fresh Folio metadata and a fresh
search index. The second reused both. Search ran after the index reported completion.
The shared heavy-work lock serialized the runs. Each run recorded a two-CPU quota and a
3 GiB memory cap.

| Metric | Budget (ms) | Wave 17 | Run 1 | Run 2 | Run 3 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cold metadata load stall | 200 | 207 | 176 | 174 | 175 |
| Warm metadata load stall | 200 | 256 | 174 | 178 | 174 |
| First page, meeting | 200 | 256 | 153 | 139 | 121 |
| First page, invoice | 200 | 204 | 128 | 123 | 132 |
| First page, recipe | 200 | 128 | 106 | 106 | 112 |
| First page, travel | 200 | 136 | 120 | 117 | 116 |
| First page, lighthouse | 200 | 160 | 138 | 144 | 129 |
| Search stall | 50 | 58 | **52** | 49 | **52** |
| Search result scroll stall | 50 | 48 | 20 | 20 | 28 |
| Notebook switch stall | 50 | 47 | 44 | 41 | 38 |
| Sidebar scroll stall (0 px in this fixture) | 50 | 0 | 0 | 0 | 0 |
| Open the 5 MB note | | 634 | 367 | 427 | 472 |
| Note-open stall | 50 | 55 | 41 | 44 | 42 |
| Reader scroll stall (36,000 px) | 50 | 71 | 40 | 44 | 43 |
| Editor-open stall | 50 | 48 | 35 | 32 | 45 |
| Editor scroll stall | 50 | 48 | 37 | 38 | 37 |
| Editor typing stall | 50 | 42 | **56** | 43 | 46 |

All three runs reached all 38 observations. Search stalls recurred in two runs, and the
editor typing miss appeared once. The largest cold and warm shelf times were 639 and 648 ms.
Peak steady resident memory across the three runs was 399 MiB. The observations apply to
this workload with warmed files. Full-scale and cold OS cache behavior remain open.

### Timing traces

Two additional runs kept the workload and limits and used a disposable copy of the QML with
phase markers and native GUI-thread stack samples about every 2 ms of CPU time. The 5 ms
benchmark ticker records gaps between callbacks, which can include GUI work, waiting and
scheduling. Marker logging and sampling add overhead, so the three stock runs establish
which budgets recur. Both traces completed all 38 observations. They each measured a 54 ms
search gap, and the first also measured 403 MiB warm steady memory.

- **Load.** The 179–184 ms maximum gaps began around the first progress frame while Main's
  objects were being created. The 180 ms cold gap in the first trace contained 89 GUI CPU
  samples, with 81 in `QQmlObjectCreator::setPropertyBinding`. The construction path is
  `WindowStartup::build` in [WindowStartup.cpp](../../src/WindowStartup.cpp#L167).
  The cold index took about 3.0 s after the shelf frame in both traces, mostly on other
  process threads. The longest load gap stayed within budget in all stock runs.
- **Search.** Each query dispatched within 5 ms of changing the field. Dispatch to result
  signal took 24–59 ms with substantial non-GUI CPU use. Signal to model assignment took
  6–15 ms. From assignment to the first result frame took 63–86 ms, including 60–83 ms of
  GUI CPU. Stacks included QML object finalization, text layout and software rendering.
  The 54 ms gaps spanned result delivery and row construction for `travel` and `invoice`,
  with roughly 44 and 42 ms of sampled GUI CPU and no cgroup throttling in those search
  phases. The repair candidate is to spread first-page model and visible delegate work
  across more event-loop turns while keeping the first row prompt. Start at
  [showSearchResults](../../src/Main.qml#L784) and the [result delegate](../../src/Main.qml#L4064).
  The dispatched query uses the worker in [SearchIndex.cpp](../../src/SearchIndex.cpp#L1008).
  The traces bound its delivery interval but do not identify individual worker hotspots.
- **Note open.** Applying the loaded note used 10–15 ms of GUI CPU. The first frame that
  contained a note part took a further 359–382 ms, with 211–230 ms of GUI CPU,
  75–80 ms of GUI runnable delay and three cap throttle periods in each trace. The path
  cuts the body on a worker and posts the parts back to the GUI.
  [NoteChunks.cpp](../../src/NoteChunks.cpp#L373) The benchmark also repeatedly looks for a
  rendered part, and the first trace sampled that lookup during a 40 ms gap.
  [tst_large_library.qml](../../tests/bench/tst_large_library.qml#L374)
- **Reader scrolling and typing.** The largest profiled reader-scroll gaps were 40 and 43 ms,
  with about 40 and 42 ms of sampled GUI CPU. Stacks included `QQuickTextEdit::updateSize`,
  document layout and text shaping as the reader updated the visible parts.
  [Main.qml](../../src/Main.qml#L2398) The typing traces stayed within budget at 46–47 ms
  and sampled `MarkdownDocument::moveWindowTo` and caret restoration.
  [MarkdownDocument.cpp](../../src/MarkdownDocument.cpp#L2198) The single 56 ms stock
  typing gap needs another same-condition reproduction before attributing it to that path.

The three stock receipts are `check.UJulZQWqkk`, `check.0fbN5o7cw5` and
`check.eOlHbDqJTA`. The two timing trace receipts are `check.vjXTs8mllH` and
`check.il5U67LuYm`.

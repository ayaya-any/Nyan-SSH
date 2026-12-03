# Terminal Performance Baseline (2026-12-03)

## Environment

- OS: Windows 11 Version 24H2
- Qt: 6.12.0 (MSVC 2022 x64)
- CPU threads reported by Qt: 20
- Build: Release
- Benchmark: `nyan_terminal_bench`
- Command:

```powershell
.\scripts\bench.ps1 -SkipBuild -OpenSslRoot $env:OPENSSL_ROOT_DIR `
  --mb 8 --chunk-kb 32 --frames 120
```

## Workload

- 8 MiB of ANSI-colored terminal output with Chinese and ASCII mixed text.
- 32 KiB input chunks.
- 1200 x 720 terminal widget, 40 rows, 5000-line scrollback.
- 120 full-screen paint frames measured after loading output.
- Search queries over a 5000-line scrollback containing a match every 10 lines.
- Log benchmark writes 8 MiB in 32 KiB chunks and flushes after every chunk (current session-log pattern).

## Results

All numbers are medians of 3 runs with the same workload.

| Metric | Baseline | Step 1: match-only maps | Step 2/3: cache + coalesced paint |
| --- | ---: | ---: | ---: |
| ANSI parser feed | 97.85 MiB/s | 104.71 MiB/s | 112.91 MiB/s |
| TerminalWidget feed | 74.62 MiB/s | 79.26 MiB/s | 105.47 MiB/s |
| Full-screen paint | 12.31 ms | 11.58 ms | 4.26 ms |
| Search cold scan | 98.89 ms | 40.32 ms | 39.18 ms |
| Search warm, 10% matching rows | 98.89 ms | 40.32 ms | 1.31 ms |
| Search warm, all rows | 94.66 ms | 51.52 ms | 4.35 ms |
| 1 MiB streaming feed+paint | 1521 ms | 1521 ms | 13.76 ms |
| Paints during 1 MiB stream | 129 | 129 | 1-2 |
| Log write + flush/chunk | 1826 MiB/s | 2700 MiB/s | 1773 MiB/s |
| Log buffered write | n/a | n/a | 2383 MiB/s |

Note: search cold scan includes building the cached text for all 5000 scrollback lines.
Warm queries are the interactive typing case and benefit from that cache.

## Additional Final-Pass Measurements

| Metric | Final |
| --- | ---: |
| Search cold scan | 49.47 ms |
| Search warm, 10% matching rows | 1.14 ms |
| Search warm, all rows | 2.09 ms |
| Full-screen paint in mixed benchmark | 5.5-6.5 ms |
| 1 MiB streaming feed+paint | 25.77 ms, 2 paints |
| Log flush/chunk, AppData | 3.93 ms / 8 MiB |
| Log buffered, AppData | 3.56 ms / 8 MiB |

Paint latency varies with system load. An earlier isolated run measured 4.26 ms;
the final mixed benchmark includes additional AppData log measurements.

### SFTP buffer benchmark (16 MiB, medians)

| Buffer | Upload | Download |
| --- | ---: | ---: |
| 64 KiB | 49.1 MiB/s | 123.9 MiB/s |
| 128 KiB | 50.4 MiB/s | 135.4 MiB/s |
| 256 KiB | 58.2 MiB/s | 122.9 MiB/s |

The production transfer path uses 128 KiB as a balanced choice: near-best upload
throughput with the best measured download throughput. SFTP `EAGAIN` sleeps were
reduced from 5 ms to 1 ms.

## Completed Optimizations

1. **Match-only search mapping**: build character-to-cell maps only for rows that
   contain the query and iterate cell vectors directly.
2. **Unicode-safe text cache**: cache per-row line text and invalidate it on feed,
   resize, reset, scrollback trim and scrollback clear.
3. **60 FPS render coalescing**: terminal feed schedules one repaint at a 16 ms
   cadence; worker reads are batched up to 512 KiB per signal.
4. **Paint hot path**: cache the 256-color ANSI palette, skip default backgrounds,
   and batch same-style/same-color single-width glyph runs.
5. **Buffered session logs**: 64 KiB block buffer, 1-second flush timer and
   flush-on-close.
6. **Cursor blink partial repaint**: blink repaint is limited to the cursor row
   rectangle instead of the whole terminal.
7. **Search mapping cache**: matching rows retain character-to-cell maps between
   queries; new output invalidates both text and mapping caches.
8. **Search backpressure**: output restarts a 200 ms debounce so a busy stream does
   not trigger a full 5000-line scan every 120 ms.
9. **Adaptive SSH worker wait**: input, resize and stop wake the worker immediately;
   idle loops wait on a condition for up to 8 ms instead of always sleeping.
10. **SFTP transfer tuning**: 128 KiB transfer blocks and 1 ms EAGAIN polling.
11. **Real AppData log benchmark**: buffered writes remain slightly faster than
    per-chunk flush on the actual application-data path.

## Remaining Candidates

1. Dirty-row repaint for terminal output updates, further reducing paint cost.
2. Background/incremental cold-search indexing.
3. Large-directory SFTP listing and UI model refresh profiling.
## 2026-12-03 Completion Pass

Final Release build: Qt 6.12.0, Windows 11 24H2. Three terminal runs were used; values below are medians.

| Metric | Final |
| --- | ---: |
| ANSI parser feed | 112.04 MiB/s |
| TerminalWidget feed | 76.13 MiB/s |
| Full-screen paint | 4.11 ms avg / 4.44 ms p95 |
| Search cold scan | 37.22 ms |
| Search warm, 10% matching rows | 0.96 ms |
| Search warm, all rows | 1.37 ms |
| Search-active paint | 4.10 ms |
| 1 MiB streaming feed+paint | 21.39 ms / 2 paints |
| Log buffered write (workspace temp) | 2.64 ms / 8 MiB |
| SFTP 128 KiB upload/download | 105.25 / 251.95 MiB/s |
| SFTP 256 KiB upload/download | 115.20 / 257.86 MiB/s |

The AppData logging cell could not be opened in the current sandbox; the existing AppData measurements from earlier isolated runs remain valid but were not re-recorded here.

### Completion-pass optimizations

1. Session profile saves and library refreshes are coalesced with single-shot timers; opening or reconnecting no longer saves the session JSON twice.
2. Sidebar cards are reused by profile id and display signature. Only changed cards are recreated; active-session changes no longer rebuild the full session list.
3. `SessionStore::recent()` uses `partial_sort`; welcome-page recent cards skip unchanged rebuilds.
4. `RemoteFileModel` now precomputes icon kind, size text, modified text and permission text; listings are moved into the model instead of copied into a second vector.
5. The duplicate SFTP listing sort was removed. The model sorts visible row indices, so directory listings only pay one sort.
6. Selected-row deduplication is `sort` + `unique` rather than repeated linear `contains()` checks.
7. TerminalScreen tracks dirty absolute rows and trimmed scrollback prefixes. TerminalWidget updates only changed search-cache entries and uses `std::deque` for O(1) scrollback trimming.
8. Search highlighting uses `lower_bound` over sorted matches, eliminating a full match scan for every visible row.
9. Terminal output paints the changed row rectangles plus old/new cursor rows; full repaint is retained for search, selection, scrolling, resize and alternate-screen transitions.
10. SSH uses a loopback wake socket with `select()`, a non-blocking libssh2 session, and offset-based pending writes. Input wakes the worker immediately instead of relying on an 8 ms poll.
11. SFTP `EAGAIN` paths wait for socket readiness via `select()` instead of unconditional 1–2 ms sleeps.

### Large directory model benchmark

Command: `.\scripts\file-model-bench.ps1 -SkipBuild --entries 10000`

| Entries | Load | Sort | Show hidden | 2,000 data calls |
| ---: | ---: | ---: | ---: | ---: |
| 10,000 | 24.14 ms | 0.49 ms | 0.47 ms | 0.88 ms |
| 50,000 | 125.14 ms | 3.08 ms | 2.51 ms | 0.59 ms |

### Remaining candidates

1. Cold search is still bounded by building text for the full 5,000-line scrollback (about 37 ms). A background/incremental prewarm could move this off the interaction path.
2. A 50,000-entry directory still spends about 125 ms building cached display metadata. Streaming rows or a worker-side prepared model could reduce first-paint latency further.
3. AppData log-path measurements should be repeated in an unrestricted environment.

## 2026-12-03 Final Optimization Pass

Release build: Qt 6.12.0, Windows 11 24H2. Terminal figures are the median of three runs after a clean Release rebuild.

| Metric | Final |
| --- | ---: |
| ANSI parser feed | 95.95 MiB/s |
| TerminalWidget feed | 74.33 MiB/s |
| Full-screen paint | 5.16 ms avg / 7.22 ms p95 |
| Search cold scan | 6.85 ms |
| Search warm, 10% matching rows | 1.19 ms |
| Search warm, all rows | 1.62 ms |
| Search-active paint | 4.95 ms |
| 1 MiB streaming feed+paint | 22.20 ms / 2 paints |
| Log buffered write (workspace temp) | 3.42 ms / 8 MiB |
| SFTP 64 KiB upload/download | 76.50 / 165.80 MiB/s |
| SFTP 128 KiB upload/download | 68.58 / 199.84 MiB/s |
| SFTP 256 KiB upload/download | 117.64 / 205.89 MiB/s |

### Final-pass optimizations

1. `SocketWakeup` now reports validity and falls back to a bounded sleep if the loopback socket cannot be created, preventing an SSH worker busy-spin.
2. Terminal dirty-row marking skips repeated insertions while the cursor stays on the same row.
3. `TerminalScreen::lineText()` uses a direct `QChar` fast path for BMP codepoints, reducing cold search cache construction from about 37 ms to about 6–7 ms.
4. `RemoteFileModel` keeps the shared read-only listing and computes display metadata lazily per queried row. The 50k-entry load dropped from about 125 ms to about 44 ms.
5. SFTP directory listings use `QSharedPointer<const QVector<SftpEntry>>`, avoiding a full queued-connection vector copy; the model consumes the same payload.
6. Command-completion history is capped at 1,000 entries, evicting the least-recently used command.
7. `SessionStore` maintains an `id -> index` hash and writes compact JSON instead of indented JSON.

### Latest file-model benchmark

Command: `.\scripts\file-model-bench.ps1 -SkipBuild --entries 10000`

| Entries | Load | Sort | Show hidden | 2,000 data calls |
| ---: | ---: | ---: | ---: | ---: |
| 10,000 | 7.56 ms | 0.61 ms | 0.57 ms | 5.41 ms |
| 50,000 | 43.66 ms | 3.90 ms | 2.81 ms | 3.42 ms |

### Remaining candidates

1. The first 50,000-entry listing still takes about 44 ms to build visible-row indices and sort; streaming the first page could reduce time-to-first-row further.
2. Terminal feed remains sensitive to system load and dirty-row bookkeeping; a compact dirty bitmap could be evaluated next.
3. SFTP upload rates are noisy between runs; buffer sizing should be re-evaluated with larger sample counts.
4. AppData log-path measurements should be repeated in an unrestricted environment.

## 2026-12-03 Post-Audit Follow-up

Clean Release rebuild, three terminal runs. Terminal table uses medians.

| Metric | Final |
| --- | ---: |
| ANSI parser feed | 103.06 MiB/s |
| TerminalWidget feed | 95.26 MiB/s |
| Full-screen paint | 4.43 ms avg / 5.11 ms p95 |
| Search cold scan | 6.26 ms |
| Search warm, 10% matching rows | 1.06 ms |
| Search warm, all rows | 1.49 ms |
| Search-active paint | 4.64 ms |
| 1 MiB streaming feed+paint | 15.26 ms / 1 paint |
| Log buffered write (workspace temp) | 2.87 ms / 8 MiB |
| SFTP 64 KiB upload/download | 67.91 / 201.61 MiB/s |
| SFTP 128 KiB upload/download | 82.49 / 249.24 MiB/s |
| SFTP 256 KiB upload/download | 128.13 / 251.61 MiB/s |

### Post-audit optimizations

1. Remote file permission sorting uses precomputed permission keys and cached case-folded name ties instead of rebuilding permission strings in the comparator.
2. The SSH worker reuses one 512 KiB receive buffer instead of allocating it on every loop iteration.
3. Sidebar refresh has a profile fingerprint fast path. With 1,000 profiles, an unchanged refresh takes about 2.1 ms instead of rebuilding the full profile list.
4. FilePanel caches the selected row set on `selectionChanged`, so status and actions do not repeatedly allocate and sort the selection.
5. SFTP socket waits are shortened from 100 ms to 25 ms for better cancellation responsiveness.
6. Command completion keeps a rebuilt candidate cache and uses `partial_sort` for the requested result limit instead of rebuilding a candidate hash on each keystroke.
7. The SFTP worker sorts directory entries once on its own thread; `RemoteFileModel` trusts that order for default name sorting. The 50k pre-sorted model load is about 1.2 ms.

### File model and sidebar benchmarks

Command: `.scriptsile-model-bench.ps1 -SkipBuild --entries 10000`

| Entries | Load | Pre-sorted load | Name sort | Permission sort |
| ---: | ---: | ---: | ---: | ---: |
| 10,000 | 6.33 ms | 0.11 ms | 0.51 ms | 1.37 ms |
| 50,000 | 39.54 ms | 1.20 ms | 3.11 ms | 7.54 ms |

Command: `.scriptssidebar-bench.ps1 -SkipBuild --profiles 1000`

| Profiles | First build | Unchanged refresh | One profile changed |
| ---: | ---: | ---: | ---: |
| 1,000 | 226.23 ms | 2.29 ms | 6.95 ms |

### Remaining candidates

1. The first creation of 1,000 sidebar cards still takes about 226 ms; lazy/virtualized session cards would be the next major UI improvement.
2. 256 KiB SFTP transfers were fastest in the latest sample, but rates remain noisy; re-evaluate the default buffer with more samples.
3. AppData log-path measurements still require an unrestricted environment.

## 2026-12-03 Sidebar Virtualization and Persistence Pass

Clean Release rebuild, Qt 6.12.0, Windows 11 24H2.

### Virtualized sidebar

The 1,000-widget card list was replaced with a `QListView`, a custom
`QAbstractListModel` and a painted `QStyledItemDelegate`. Search now filters
visible model rows instead of toggling one widget per profile.

Command: `.\scripts\sidebar-bench.ps1 -SkipBuild --profiles 1000`

| Profiles | First build | Unchanged refresh | One profile changed | Search filter |
| ---: | ---: | ---: | ---: | ---: |
| 1,000 | 4.30 ms | 2.55 ms | 3.82 ms | 0.87 ms |

The previous widget-card implementation took 226.23 ms for the first build and
6.95 ms for a one-profile change. First build is about 53x faster; changed
profile refresh is about 1.8x faster. Unchanged refresh remains around 2.5 ms
because it still hashes all profiles before taking the fast path.

### Async session persistence

`SessionStore::writeSnapshot()` is now a thread-safe snapshot writer. MainWindow
serializes and commits the JSON on a QtConcurrent worker; a close or destructor
flushes synchronously so pending data is never lost. The benchmark measures the
worker-side work that no longer blocks the UI thread.

Command: `.\scripts\session-store-bench.ps1 -SkipBuild`

| Profiles | Median snapshot+write |
| ---: | ---: |
| 1,000 | 24.00 ms |
| 5,000 | 106.16 ms |

### SFTP buffer decision

Five benchmark rounds of 16 MiB transfers against the local paramiko server.
Medians:

| Buffer | Upload | Download |
| ---: | ---: | ---: |
| 64 KiB | 71.14 MiB/s | 207.45 MiB/s |
| 128 KiB | 75.79 MiB/s | 215.77 MiB/s |
| 256 KiB | 126.63 MiB/s | 225.46 MiB/s |

The production SFTP transfer buffer is now 256 KiB. It was consistently the
fastest upload choice and the best download median in this sample set.

### Terminal dirty-row bitmap

`TerminalScreen` now tracks changed rows in a compact 64-bit bitmap instead of
a `QSet<int>`. Three benchmark runs; table uses medians.

| Metric | Median |
| --- | ---: |
| ANSI parser feed | 105.43 MiB/s |
| TerminalWidget feed | 97.02 MiB/s |
| Full-screen paint | 4.45 ms avg / 4.97 ms p95 |
| Search cold scan | 5.42 ms |
| Search warm, 10% matching rows | 1.06 ms |
| Search warm, all rows | 1.64 ms |
| Search-active paint | 4.55 ms |
| 1 MiB streaming feed+paint | 14.70 ms / 1 paint |
| Log write + flush/chunk | 3.39 ms / 8 MiB |
| Log buffered write | 3.23 ms / 8 MiB |

The AppData log-path cells still cannot be opened in the current sandbox; they
remain a measurement gap rather than a regression signal.

### Remaining candidates

1. The 5,000-profile session snapshot still takes about 106 ms of background
   work. An incremental or binary persistence format could shorten close-time
   flushing for very large libraries.
2. 50,000-entry SFTP listings still spend about 44 ms building visible-row
   indices before the first page.
3. AppData log-path measurements should be repeated in an unrestricted
   environment.

## 2026-12-03 Second Optimization Audit Pass

Clean Release rebuild, Qt 6.12.0, Windows 11 24H2.

### Sidebar scaling

Sidebar now uses a SessionStore revision for O(1) unchanged refreshes, builds
search keys lazily, updates changed rows with dataChanged/layoutChanged instead
of a full model reset, and no longer stores a duplicate profile vector.
Medians of three runs:

| Profiles | First build | Unchanged | One changed | Search cold | Search warm |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1,000 | 0.49 ms | 0.00 ms | 0.76 ms | 1.73 ms | 0.23 ms |
| 5,000 | 2.53 ms | 0.00 ms | 3.29 ms | 5.21 ms | 0.53 ms |
| 10,000 | 4.85 ms | 0.00 ms | 7.13 ms | 9.91 ms | 0.84 ms |

For comparison, before this pass the 5,000-profile numbers were about
19.1 ms first build, 11.5 ms unchanged and 19.3 ms for one changed profile.
Cold search pays the one-time search-key build; later keystrokes use the cache.

### Session persistence and recent profiles

`SessionStore::recent(4)` now uses `std::partial_sort_copy` and no longer copies
the complete profile list. In the session-store benchmark, recent(4) takes
0.18 ms with 1,000 profiles and about 1.0 ms with 5,000 profiles.

Full snapshot persistence remains background work, with a synchronous flush on
close. The JSON writer now omits empty and default fields; the worker-side
snapshot is about 20 ms for 1,000 profiles and 88 ms for 5,000 profiles, down
from about 24 ms and 113 ms. A format change would still be required to
reduce the close-time worst case further.

### Terminal input and paint

`TerminalScreen::feed()` now parses the original byte buffer directly when no
partial UTF-8 sequence is pending, and runs printable ASCII through a fast path.
Terminal paint no longer resolves background colors for ordinary default cells.
Five runs; table uses medians:

| Metric | Median |
| --- | ---: |
| ANSI parser feed | 110.70 MiB/s |
| TerminalWidget feed | 96.16 MiB/s |
| Full-screen paint | 4.48 ms avg / 5.07 ms p95 |
| Search cold scan | 5.75 ms |
| Search warm, 10% matching rows | 1.05 ms |
| 1 MiB streaming feed+paint | 14.01 ms / 1 paint |

### SFTP upload buffer and file model

The production SFTP upload path now reads into one reusable 256 KiB buffer
instead of allocating a QByteArray for every block. Five 16 MiB rounds produced
medians of 111.63 MiB/s upload and 221.68 MiB/s download for 256 KiB.

RemoteFileModel precomputes case-folded name keys for unsorted default-name
sorts. The normal SFTP path is already worker-sorted, so a 50,000-entry
pre-sorted model load remains below 1 ms; the unsorted fallback is about
40 ms.

### Welcome page

WelcomePage now updates and reuses its four recent-session cards instead of
deleting and recreating them on every profile refresh.

### Remaining candidates

1. Very large session libraries still pay about 88 ms for a full compact JSON
   snapshot at close time. An incremental or binary persistence format would be
   needed to improve that path safely.
2. AppData log-path measurements still require an unrestricted environment.
3. The unsorted 50,000-entry file-model fallback could be improved with a
   more specialized name-sort representation.

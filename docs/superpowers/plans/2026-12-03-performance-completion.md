# Performance Completion Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [x]`) syntax for tracking.

**Goal:** Implement every optimization identified in the 2026-12-03 performance audit while preserving existing SSH, terminal, SFTP and session behavior.

**Architecture:** Add observable state where performance depends on it: coalesced session persistence, reusable sidebar cards, a cached remote-file model, terminal row-change notifications, incremental search text caches and event-driven worker waits. Every task keeps the existing public behavior and is covered by a focused regression target before the optimization is applied.

**Tech Stack:** C++20, Qt 6.12 Widgets/Test, libssh2 1.11, CMake/Ninja, PowerShell test scripts.

**Spec:** `docs/performance/2026-12-03-terminal-baseline.md`

## Global Constraints

- Do not change SSH authentication, host-key verification, terminal escape handling or transfer semantics.
- Keep alternate-screen applications and terminal search results correct.
- Preserve the existing command completion and tab-input behavior.
- Every benchmark and regression command must be run after implementation.
- Do not stage `tests/fixtures/` or `tests/server/authorized_keys.extra`.

---

### Task 1: Coalesce session persistence and refresh work

**Files:**
- Modify: `src/ui/MainWindow.h`
- Modify: `src/ui/MainWindow.cpp`
- Modify: `src/ui/SessionTab.cpp`
- Modify: `src/ui/Sidebar.h`
- Modify: `src/ui/Sidebar.cpp`
- Modify: `src/core/SessionStore.cpp`
- Test: `tests/sidebar_test.cpp`
- Test: `tests/unit/test_main.cpp`
- Modify: `CMakeLists.txt`
- Modify: `scripts/test.ps1`

**Interfaces:**
- `SessionStore::recent(int limit)` keeps returning newest profiles, but uses `std::partial_sort`.
- `Sidebar::setProfiles(const QVector<SessionProfile> &)` reuses cards by profile id.
- `MainWindow` owns all `SessionStore::save()` calls through a single-shot timer.

- [x] **Step 1: Write the failing sidebar reuse test.**
- [x] **Step 2: Run `nyan_sidebar_test` and confirm the current sidebar creates new cards.**
- [x] **Step 3: Add a `SessionStore::recent()` ordering test, then switch its copy-sort to `partial_sort`.**
- [x] **Step 4: Diff sidebar cards by id and display signature; reuse widgets, recreate only changed cards.**
- [x] **Step 5: Remove `SessionStore::save()` from `SessionTab::startWorker()`; debounce MainWindow saves and library refreshes.**
- [x] **Step 6: Run `nyan_sidebar_test`, core tests and the full UI integration.**

### Task 2: Replace the remote-file model data path

**Files:**
- Create: `src/ui/RemoteFileModel.h`
- Create: `src/ui/RemoteFileModel.cpp`
- Modify: `src/ui/FilePanel.cpp`
- Modify: `src/ui/FilePanel.h`
- Modify: `src/core/SftpWorker.cpp`
- Create: `tests/remote_file_model_test.cpp`
- Create: `tests/bench/file_model_benchmark.cpp`
- Modify: `CMakeLists.txt`
- Modify: `scripts/test.ps1`

**Interfaces:**
- `RemoteFileModel::setEntries(QVector<SftpEntry>)` takes ownership by value.
- `RemoteFileModel` stores cached icon kind, size text, modified text and permission text.
- `RemoteFileModel::containsName(const QString &) const` replaces FilePanel's duplicate vector scan.

- [x] **Step 1: Write a failing model test for directory-first sorting, hidden filtering, icon categories and cached display text.**
- [x] **Step 2: Run the model test and confirm the extracted model does not exist yet.**
- [x] **Step 3: Build the model with `QVector<DisplayEntry>` plus `QVector<int> m_visibleRows`; precompute display metadata once.**
- [x] **Step 4: Remove `m_entries` from `FilePanel`; move listings into the model and remove the duplicate SFTP sort.**
- [x] **Step 5: Replace selected-row `contains()` deduplication with sorted unique row indices.**
- [x] **Step 6: Add the 10k/50k model benchmark and run it before/after switching FilePanel to the new model.**

### Task 3: Track terminal row changes and make search incremental

**Files:**
- Modify: `src/term/TerminalScreen.h`
- Modify: `src/term/TerminalScreen.cpp`
- Modify: `src/term/TerminalWidget.h`
- Modify: `src/term/TerminalWidget.cpp`
- Test: `tests/unit/test_main.cpp`
- Test: `tests/terminal_search_test.cpp`

**Interfaces:**
- `TerminalScreen::RowChanges { bool all; QVector<int> rows; }`
- `TerminalScreen::takeRowChanges()` returns accumulated changed absolute rows and clears them.
- `TerminalWidget` updates only changed search-cache rows instead of rebuilding all scrollback text.

- [x] **Step 1: Add a failing `TerminalScreen` test that feeds one line and expects a small changed-row set, then feeds `ESC[2J` and expects `all == true`.**
- [x] **Step 2: Run the core test and confirm the new API is missing.**
- [x] **Step 3: Mark rows changed from mutable line access and mark `all` for resets, resizes, scrollback trimming and full-screen clears.**
- [x] **Step 4: Consume `takeRowChanges()` in TerminalWidget, update only changed `m_searchLineCache` entries and clear their column maps.**
- [x] **Step 5: Add search tests covering output, erase, resize and alternate-screen transitions; run the search and render tests.**

### Task 4: Index search highlights and repaint dirty rows only

**Files:**
- Modify: `src/term/TerminalWidget.h`
- Modify: `src/term/TerminalWidget.cpp`
- Test: `tests/terminal_search_test.cpp`
- Test: `tests/terminal_render_test.cpp`
- Benchmark: `tests/bench/terminal_benchmark.cpp`

**Interfaces:**
- Search painting uses `std::lower_bound` over sorted matches instead of scanning every match for every visible row.
- `TerminalWidget::scheduleRender(QRegion)` accumulates output row rectangles.
- Paint falls back to a full widget update for scrolling, search, selection, resize and alternate-screen state.

- [x] **Step 1: Add a failing render test that feeds one output line and expects the output paint region to be shorter than half the widget.**
- [x] **Step 2: Add a search regression with multiple matches on one row and matches across scrollback.**
- [x] **Step 3: Replace per-row full match scans with a lower-bound row range.**
- [x] **Step 4: Accumulate changed-row rectangles and old/new cursor rows; include the scrollbar strip when total lines change.**
- [x] **Step 5: Run search/render tests and extend the benchmark with search-active paint and post-output query timings.**

### Task 5: Replace worker polling and expensive paste slicing

**Files:**
- Create: `src/core/SocketWakeup.h`
- Create: `src/core/SocketWakeup.cpp`
- Modify: `src/core/SshConnection.h`
- Modify: `src/core/SshConnection.cpp`
- Modify: `src/core/SshWorker.h`
- Modify: `src/core/SshWorker.cpp`
- Modify: `src/core/SftpWorker.cpp`
- Test: `tests/unit/test_main.cpp`
- Test: `tests/ssh_worker_test.cpp`
- Test: `tests/sftp_worker_test.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- `SocketWakeup` provides a loopback descriptor readable by `select()`, plus `wake()` and `drain()`.
- `SshConnection::socketDescriptor()` exposes the SSH socket for readiness waits.
- `SshConnection::setBlocking(bool)` lets the terminal loop handle `EAGAIN` after `select()`.
- `SshWorker` keeps a write offset instead of calling `pending.remove(0, written)`.
- SFTP `EAGAIN` paths wait for socket readiness instead of unconditional 1–2 ms sleeps.

- [x] **Step 1: Add a failing `SocketWakeup` unit test that sends a byte and verifies select readiness.**
- [x] **Step 2: Implement the loopback wake channel and use it with `select()` in the SSH loop.**
- [x] **Step 3: Set the terminal session non-blocking after shell setup and preserve the existing EAGAIN handling.**
- [x] **Step 4: Add readiness waits to SFTP directory and transfer loops; keep cancellation checks at the existing cadence.**
- [x] **Step 5: Replace `pending.remove(0, written)` with a consumed-offset cursor.**
- [x] **Step 6: Run SSH worker, keyboard-interactive, fallback, SFTP worker and UI integration tests.**

### Task 6: Final benchmarks, docs and regression verification

**Files:**
- Modify: `docs/performance/2026-12-03-terminal-baseline.md`
- Modify: `README.md` if command surfaces change

- [x] **Step 1: Run three terminal benchmark passes and record medians.**
- [x] **Step 2: Run the file-model benchmark for 10k and 50k entries.**
- [x] **Step 3: Run `scripts/test.ps1 -Configuration Release -SkipBuild ...`.**
- [x] **Step 4: Run `nyan_ui_probe --screenshot build/final-perf-ui-2.png` and inspect it.**
- [x] **Step 5: Confirm `git status` contains only intended changes plus pre-existing untracked fixtures.**
- [x] **Step 6: Commit in focused commits.**

## Final Verification

- [x] Clean Release build.
- [x] Full test script.
- [x] Terminal benchmark.
- [x] File-model benchmark.
- [x] UI probe screenshot.

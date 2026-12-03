# Post-Audit Optimization Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement all seven remaining optimization items from the second post-commit audit.

**Architecture:** Keep each optimization local to its current owner and add a regression or benchmark where the behavior is measurable.

**Tech Stack:** C++20, Qt 6.12 Widgets/Core, libssh2, CMake/Ninja, QtTest.

---

- [x] **Task 1:** Precompute permission sort keys and cached name ties in `RemoteFileModel`.
- [x] **Task 2:** Reuse the SSH receive buffer across worker loop iterations.
- [x] **Task 3:** Add a Sidebar profile fingerprint fast path and a 1,000-profile benchmark.
- [x] **Task 4:** Cache FilePanel selected rows and update them only on selection changes.
- [x] **Task 5:** Shorten SFTP socket waits to 25 ms.
- [x] **Task 6:** Cache CommandCompletion candidates and use `partial_sort` for limited results.
- [x] **Task 7:** Sort SFTP directory entries on the worker thread and trust the order in the model for default name sorting.
- [x] **Verification:** Clean Release build, full test suite, terminal/file-model/sidebar/SFTP benchmarks.

## Follow-up: Virtualization and Persistence

- [x] **Task 8:** Replace sidebar session widgets with a `QListView`, list model and painted delegate.
- [x] **Task 9:** Move sidebar search filtering into the model with precomputed case-folded keys.
- [x] **Task 10:** Add model-level sidebar tests for sorting, filtering, click activation and reset avoidance.
- [x] **Task 11:** Add `SessionStore::writeSnapshot()` and move JSON serialization/file commit to a QtConcurrent worker.
- [x] **Task 12:** Add a 1,000/5,000-profile session persistence benchmark.
- [x] **Task 13:** Re-evaluate the SFTP transfer buffer over five rounds and switch the default to 256 KiB.
- [x] **Task 14:** Replace terminal changed-row `QSet<int>` tracking with a compact 64-bit bitmap.
- [x] **Verification:** Clean Release build, full test suite, sidebar/session-store/SFTP/terminal benchmarks.

## Follow-up: Second Optimization Audit

- [x] **Task 15:** Add a SessionStore revision and use it for O(1) unchanged Sidebar refreshes.
- [x] **Task 16:** Build Sidebar search keys lazily and remove the duplicate profile vector.
- [x] **Task 17:** Update unchanged Sidebar rows with dataChanged and reordered rows with layoutChanged.
- [x] **Task 18:** Use `std::partial_sort_copy` for `SessionStore::recent(limit)`.
- [x] **Task 19:** Remove the per-feed byte copy and add an ASCII run fast path in `TerminalScreen::feed()`.
- [x] **Task 20:** Reuse the SFTP upload read buffer and reduce terminal paint color work.
- [x] **Task 21:** Reuse WelcomePage recent cards and precompute RemoteFileModel name sort keys when needed.
- [x] **Task 22:** Omit empty/default fields from persisted session JSON to reduce snapshot size and save time.
- [x] **Verification:** Clean Release build, full test suite, sidebar/session/file-model/terminal/SFTP benchmarks, UI screenshot and async-save smoke test.

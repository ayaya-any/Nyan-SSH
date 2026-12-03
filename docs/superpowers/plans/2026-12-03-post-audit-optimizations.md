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

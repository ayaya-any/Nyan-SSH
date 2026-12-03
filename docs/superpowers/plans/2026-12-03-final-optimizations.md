# Final Optimization Pass Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement the seven remaining optimization and robustness items identified by the post-commit audit.

**Architecture:** Keep each change local to the existing owner: SocketWakeup for wake fallback, TerminalScreen/Widget for dirty rows and search text, RemoteFileModel plus SftpWorker for large-list ownership, CommandCompletionModel for bounded history, SessionStore for id indexing and compact persistence.

**Tech Stack:** C++20, Qt 6.12 Widgets/Core, libssh2, CMake/Ninja, QtTest.

---

- [x] **Task 1:** Add a safe fallback when the wake socket cannot be created.
- [x] **Task 2:** Avoid repeated QSet insertion while the cursor stays on one terminal row.
- [x] **Task 3:** Add an ASCII/BMP fast path to `TerminalScreen::lineText`.
- [x] **Task 4:** Make `RemoteFileModel` display metadata lazy and cache only rows actually queried.
- [x] **Task 5:** Bound command-completion history and preserve ranking behavior.
- [x] **Task 6:** Add a SessionStore `id -> index` map and compact JSON persistence.
- [x] **Task 7:** Pass SFTP listings through a shared read-only payload and keep the model on the same payload.
- [x] **Verification:** Search/render/model/completion/session tests, full Release suite, terminal/file-model/SFTP benchmarks.

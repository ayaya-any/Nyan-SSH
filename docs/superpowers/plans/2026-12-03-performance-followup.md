# Performance Follow-up Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Remove the remaining measured terminal, search, SSH polling, SFTP and logging performance bottlenecks without changing user-facing behavior.

**Architecture:** Keep changes inside the existing terminal widget, SSH worker, SFTP worker and log writer. Each step adds regression coverage and is validated with `nyan_terminal_bench` or a dedicated integration probe.

**Tech Stack:** C++20, Qt 6.12 Widgets/Test, libssh2, CMake/Ninja, PowerShell test scripts.

**Spec:** `docs/performance/2026-12-03-terminal-baseline.md`

## Global Constraints

- Preserve existing terminal text, selection, search and completion behavior.
- Keep alternate-screen applications working.
- Do not add remote-side protocols or shell hooks.
- Every performance change must be measured before and after.
- Full SSH/SFTP/UI regression must pass before completion.

---

### Task 1: Cursor blink and partial row repaint

**Files:**
- Modify: `src/term/TerminalWidget.h`
- Modify: `src/term/TerminalWidget.cpp`
- Test: `tests/terminal_search_test.cpp`
- Benchmark: `tests/bench/terminal_benchmark.cpp`

**Interfaces:**
- Produces: `QRect cursorRect() const` used by blink repaint.
- Produces: paint-loop row clipping from `QPaintEvent::rect()`.

- [ ] **Step 1: Add a regression test that blink repaint does not request a full terminal rectangle.**

```cpp
class PaintRegionProbe : public QObject {
public:
    QRegion lastRegion;
protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Paint)
            lastRegion = static_cast<QPaintEvent *>(event)->region();
        return false;
    }
};
```

- [ ] **Step 2: Verify the test fails because blink currently calls `update()`.**

Run: `build\Release\nyan_terminal_search_test.exe`

- [ ] **Step 3: Add `cursorRect()` and update only that rectangle from the blink timer.**

```cpp
void TerminalWidget::updateCursorBlink()
{
    if (m_scrollOffset == 0)
        update(cursorRect().adjusted(-1, -1, 1, 1));
}
```

- [ ] **Step 4: Clip row painting to the event rectangle and verify the test passes.**

Run: `scripts/bench.ps1 -SkipBuild ... --frames 120`

- [ ] **Step 5: Verify text rendering with `nyan_ui_probe`.

### Task 2: Search mapping cache and streaming backpressure

**Files:**
- Modify: `src/term/TerminalWidget.h`
- Modify: `src/term/TerminalWidget.cpp`
- Test: `tests/terminal_search_test.cpp`

**Interfaces:**
- Produces: per-row cached cell-column maps invalidated with text cache.
- Produces: debounced search refresh that restarts on new terminal output.

- [ ] **Step 1: Extend the output-invalidation test to search twice after a new feed.**

```cpp
terminal.setSearchQuery(QStringLiteral("alpha"));
terminal.feed(QByteArrayLiteral("alpha again\r\n"));
QTRY_COMPARE_WITH_TIMEOUT(terminal.searchResultCount(), 2, 1000);
```

- [ ] **Step 2: Verify current tests pass before optimization.**

Run: `build\Release\nyan_terminal_search_test.exe -o ...`

- [ ] **Step 3: Cache `QVector<int>` mappings per row and rebuild only when text cache is dirty.**

- [ ] **Step 4: Restart the 200 ms search timer on every feed while search is active.**

- [ ] **Step 5: Benchmark cold and warm searches.**

### Task 3: Adaptive SSH worker wait

**Files:**
- Modify: `src/core/SshWorker.h`
- Modify: `src/core/SshWorker.cpp`
- Test: `tests/ssh_worker_test.cpp`

**Interfaces:**
- Produces: `wake()` condition used by write/resize/stop paths.
- Replaces fixed 8 ms polling with an 8 ms timed wait and immediate wake on input.

- [ ] **Step 1: Run the existing SSH worker integration test as baseline.**

Run: `build\Release\nyan_ssh_worker_test.exe --port 2222`

- [ ] **Step 2: Add a `QWaitCondition`/`QMutex` pair to `SshWorker`.**

- [ ] **Step 3: Wake the worker from `enqueueWrite()`, `requestResize()` and `requestStop()`.**

- [ ] **Step 4: Wait up to 8 ms only after a full idle loop.**

- [ ] **Step 5: Re-run password, keyboard-interactive and fallback worker tests.**

### Task 4: SFTP transfer benchmark and tuning

**Files:**
- Create: `tests/bench/sftp_benchmark.cpp`
- Modify: `CMakeLists.txt`
- Modify: `src/core/SftpWorker.cpp`

**Interfaces:**
- Benchmark measures upload/download MiB/s with 64/128/256 KiB buffers.
- Transfer buffer default becomes the best measured size; EAGAIN sleep uses 1 ms.

- [ ] **Step 1: Add the benchmark target and connect to the local test server.**

- [ ] **Step 2: Record 64 KiB baseline for a 16 MiB upload and download.**

- [ ] **Step 3: Compare 128 KiB and 256 KiB runs.**

- [ ] **Step 4: Apply the best buffer size and 1 ms EAGAIN sleep.**

- [ ] **Step 5: Re-run `nyan_sftp_worker_test` and UI integration.**

### Task 5: Real AppData log measurement

**Files:**
- Modify: `tests/bench/terminal_benchmark.cpp`
- Modify: `docs/performance/2026-12-03-terminal-baseline.md`

**Interfaces:**
- Benchmark writes/deletes a temporary log under `AppPaths::logsDir()`.

- [ ] **Step 1: Add a real AppData-path metric using `SessionLogWriter`.**

- [ ] **Step 2: Compare per-chunk flush with buffered writes.**

- [ ] **Step 3: Tune the flush interval only if measurements show a benefit.**

- [ ] **Step 4: Record final numbers in the performance baseline.**

### Final Verification

- [ ] Run a clean Release build.
- [ ] Run `scripts/test.ps1` with the local SSH server.
- [ ] Run the terminal benchmark three times and record medians.
- [ ] Inspect `nyan_ui_probe` rendering.
- [ ] Confirm no unrelated untracked fixtures are staged.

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

## Before / After

Baseline and the first optimization were measured with the same workload, three runs each.
The table shows medians.

| Metric | Baseline | After search map fix | Change |
| --- | ---: | ---: | ---: |
| ANSI parser feed | 97.85 MiB/s | 104.71 MiB/s | noise-level |
| TerminalWidget feed | 74.62 MiB/s | 79.26 MiB/s | noise-level |
| Full-screen paint | 12.31 ms | 11.58 ms | noise-level |
| Search, 10% matching rows | 98.89 ms/query | 40.32 ms/query | -59.2% |
| Search, all rows | 94.66 ms/query | 51.52 ms/query | -45.6% |
| Search p95, 10% matching rows | 133.15 ms | 64.57 ms | -51.5% |
| Search p95, all rows | 123.54 ms | 70.61 ms | -42.8% |
| Log write + flush/chunk | 1826 MiB/s | 2700 MiB/s | noisy / cache-bound |

## Interpretation

1. **Search remains the clearest UI hotspot even after the first fix.** Building the
   cell-column map only for matching rows cut query time roughly in half, but a warm
   query still takes 40-70 ms and can cause a noticeable hitch.
2. **Paint has limited headroom.** At roughly 12 ms per full-screen paint, a sustained
   60 FPS target leaves only ~4.5 ms for parsing, IPC and other UI work. Additional
   work per SSH chunk can drop frames.
3. **Parser/feed throughput is healthy for the tested size.** The remaining cost is
   mostly rendering, search rescans and update frequency, not ANSI parsing itself.
4. **Per-chunk log flush is not the first bottleneck on this machine.** The temporary
   file path is heavily cached; keep buffered logging as a lower-priority optimization
   and re-measure on the real `%APPDATA%` path if required.

## Completed Optimization

- Search now skips the character-to-cell map for rows that do not contain the query.
- Matching-row maps iterate the cell vector directly instead of calling `cellAt` for
  every column and allocating a temporary `QString` for each glyph.
- Added a Unicode regression test covering Chinese wide characters and emoji surrogate
  pairs.

## Next Optimization Order

1. Search cache/incremental scan: cache per-row text and mapping between keystrokes,
   invalidating on terminal feed/resize; target sub-20 ms warm-query latency.
2. Paint: cache resolved ANSI colors, batch same-style glyph runs, and coalesce frames
   instead of painting every feed iteration.
3. SSH ingestion: combine multiple channel reads into one worker signal per loop and
   coalesce UI updates at roughly 60 FPS.
4. Session logging: buffer writes with periodic flush plus flush-on-close.
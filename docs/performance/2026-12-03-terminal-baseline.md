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

## Completed Optimizations

1. **Match-only search mapping**: build character-to-cell maps only for rows that
   contain the query and iterate cell vectors directly.
2. **Unicode-safe cache**: cache per-row line text and invalidate it on feed, resize,
   reset, scrollback trim and scrollback clear. Chinese wide characters and emoji
   surrogate pairs remain covered by tests.
3. **60 FPS render coalescing**: terminal feed schedules a single repaint at a
   16 ms cadence instead of repainting for every SSH data chunk. Non-streaming UI
   actions still repaint immediately.
4. **Worker read batching**: multiple channel reads are combined into one signal per
   read loop, capped at 512 KiB per batch.
5. **Paint hot path**: cache the 256-color ANSI palette, skip default backgrounds,
   and batch same-style/same-color single-width glyph runs into one `drawText` call.
6. **Buffered session logs**: use a dedicated writer with a 64 KiB block buffer,
   a 1-second flush timer, and final flush-on-close instead of write+flush per chunk.

## Interpretation

- The streaming case is now bounded by parsing and event-loop cadence rather than
  full-screen paint per network chunk.
- Search feels interactive after the first warm-up scan. A cold search over 5000
  lines still takes about 40 ms, which is acceptable but can be further reduced by
  caching the cell mapping as well.
- Full-screen paint now has substantial headroom for additional UI work.
- Session logs now write in 64 KiB blocks and flush once per second/on close,
  reducing write/flush syscalls. Synthetic temp-file throughput is cache-bound;
  real-disk I/O should be measured separately if needed.

## Next Optimization Order

1. Cache per-row character-to-cell mappings to reduce cold search scans.
2. Implement dirty-row or dirty-region repaint for small terminal updates.
3. Profile SFTP large-file transfers and large-directory listing.
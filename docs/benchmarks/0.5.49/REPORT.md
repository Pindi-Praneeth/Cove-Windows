# Cove 0.5.49 performance and validation

These are matched measurements of private predecessor/candidate builds on one Windows laptop, not guarantees for the public binary or whole-app/battery improvements. The stable public binary is rebuilt by Windows CI from the public source; it excludes owner-only artwork.

| Isolated workload | Before | After | Scope |
|---|---:|---:|---|
| Idle context switches/s | 819.3 | 14.86 | .44 to .46, six alternating quiet tests |
| Idle private commit (MiB) | 37.51 | 37.32 | Same .44/.46 comparison; essentially unchanged |
| Large encrypted Shelf (1,000 synthetic items), peak private commit (MiB) | 42.58 | 30.72 | .44/.46, matching records |
| Shelf parsing (ms) | 13.87 | 10.98 | Same synthetic workload |
| Large JPEG decode (ms) | 46.82 | 42.73 | .44/.46 WIC path; exact pixel parity |
| Closed empty mixer-group diagnostic, switches/s | 48.93 | 5.00 | .46/.47, targeted instrumentation |
| Synthetic overlay constructor + first frame + DwmFlush (ms median) | 123.06 | 38.10 | .48/.49 optional GPU preview, five trials per path, existing synthetic texture |

The Shelf visible-row change visited 153,376 versus 20,000,000 items over 10,000 synthetic frames (2,000 cards), matching checksums. The absolute geometry-only saving was approximately 0.0045 ms/frame, not a whole-app speedup. 25,048 layout parity cases and 321 control-policy cases passed. The optional GPU preview remains off by default; real acquisition, display, and end-to-end UX have not been certified. The private .49 clean native build and native window suite passed; the new public CI gate is separate.

Search code is unchanged from [0.5.44](../0.5.44/REPORT.md). No new service, compiler-runtime dependency, or search index. No battery-life, physical multi-display or production-wide claims.

## Evidence scope
The numeric JSON is a transcription of the matched experiments. No owner logs, clipboard data, local paths, private icons or private screenshots are included. See the attached public CI VALIDATION.txt and PERF-REPORT.json for the exact public commit's hosted fixture.

# Cove search experiments — final comparison
**Tested December 29, 2026, Central time on a Windows 11 x64 laptop (Ryzen 9 6900HS, Radeon RX 6700S, 16 GB RAM).**

## Decision: 0.5.44 RC
Use .44 as the default release candidate. It retains every .43 correction, materially accelerates warm app/settings result publication, preserves final relevance and row identity, and needs no external index or application. .45 is a useful optional file-search experiment, not a good universal replacement. .43 is the conservative fallback.

### Real production search worker
Each exact compiled production implementation was linked into the same standalone harness. We ran 23 query cases, four rounds per pass, two alternating passes for each configuration (184 queries/configuration, 736 total). The warm app catalog was prepared once per process. The stopwatch starts before Request and ends at the observed immutable result snapshot; this excludes keyboard dispatch, screen presentation, and cold catalog initialization. Medians/p95 are measured milliseconds. No private file paths were logged.

| Metric | .43 Windows Search | .44 staged | .45 Everything on | .45 Everything off |
|---|---:|---:|---:|---:|
| First expected app p50 | 129.32 | **0.45** | 147.68 | 128.57 |
| First expected app p95 | 151.45 | **0.50** | 159.76 | 140.97 |
| App expected hits | 48/48 | 48/48 | 48/48 | 48/48 |
| App full result p50 | 129.32 | 129.42 | 147.68 | 128.57 |
| First expected settings p50 | 134.17 | **0.44** | 143.36 | 136.00 |
| First expected settings p95 | 148.28 | **0.51** | 157.23 | 143.04 |
| Settings expected hits | 16/16 | 16/16 | 16/16 | 16/16 |
| New synthetic files retrieved | 0/64 | 0/64 | **64/64** | 0/64 |
| New file positive p50 | — | — | 123.96 | — |
| Already-indexed public shortcut hits | **40/40** | **40/40** | 32/40 | **40/40** |
| Public shortcut positive p50 | 129.10 | 126.23 | 139.07 | 126.46 |
| Negative/no-match final p50 | 123.92 | 124.00 | 154.30 | 124.52 |
| Query timeouts | 0 | 0 | 0 | 0 |

The eight synthetic files were present locally but Windows Search returned zero indexed rows for either prepared corpus. Everything matched all eight on eight repeats. This is a coverage win, not an equal-hit latency comparison. For the five already-indexed standard Windows Start Menu shortcuts (40 trials), .45 missed the exact Task Manager shortcut on all eight repeats despite returning nonempty results; therefore it avoided native fallback and failed this recall case. On the 32 common positive public-shortcut trials, same-binary .45-off p50 127.54 ms vs .45-on 139.07 ms, median paired delay +11.94 ms. On app queries, .45 same-binary enabled paired delay was +17.39 ms. It did improve final settings first-place ranking (16/16 vs 8/16 native), while .44 preserves native final rank; .44 first results arrive promptly before file enrichment.

The .44 paired first-app median improvement was 128.88 ms (48 same-query pairs); settings 133.73 ms (16 pairs). The final app results took 129.42 vs 129.32 ms, not slower in a meaningful way. No new worker/index/service. The 120 controlled synthetic delayed-provider tests separately passed identical final sorted targets, stable identity, partial-caching refusal, cancellation and scope checks. Cold catalogs still use the original debounce.

### Idle Cove process resources
Two alternating 14-second PID-matched counter passes per exact executable (28 valid samples per build, no missed/invalid samples), hidden quiet verification fixture with media disabled. Results summarize the two run means/snapshots; short measurements vary, so do not infer a statistically proven CPU reduction.

| Metric | .43 | .44 | .45 |
|---|---:|---:|---:|
| Idle private commit (MiB) | 37.73 | **37.75** | 37.22 |
| Idle working set (MiB) | 58.80 | 59.06 | 58.37 |
| Idle CPU (% of one logical core) | 0.60 | **0.21** | 0.36 |
| Context switches/sec | 368.81 | 297.35 | 261.07 |
| EXE size (bytes) | 8,181,248 | 8,183,296 | 8,210,432 |

No post-warm drawer frames in any run. .44 had zero post-warm pill frames in both; .43 and .45 had at most one. The .44 EXE grew only 2 KiB from .43. Idle commit is effectively unchanged. The standalone search-worker peak commit also stayed similar (~6.2–6.4 MiB) and aggregate process CPU across a pass was about 0.8 s for .43/.44 versus ~1.1 s for .45-on. This is worker process CPU, not full app CPU.

### Switchblade and Everything, installed on this machine
Switchblade v0.1.15 x64 ordinary tray-state observation (one short sample, not the same Cove verification fixture): private commit 265.68 MiB, working set 137.29 MiB, CPU 0% of one core during the observed interval, context switches **1.03/sec**. Cove is much lighter in measured private commit but Switchblade is much quieter in this observation. The tagged Switchblade --bench-json ran successfully on this Windows laptop: 40,000 generated file entries/demo app fixture; summon p50 110 microseconds; sum of 14 search-query medians 3,744 microseconds (~267 microseconds per query); run query 139 microseconds; safr query 440 microseconds. Different corpus and assay, so this cannot prove Cove beats Switchblade's end-to-end speed. Cove's recurring two hot threads still deserve stack-attributed profiling; no false wakeup improvement claim.

Everything standard 1.4.1.1032 x86 client plus service: observed private commit ~204.92 MiB together, working set ~226.59 MiB. Client CPU increased 0.03125 s during 14 s ordinary idle; service CPU inaccessible. .45 adds no index, DLL, new service or long-running poll, but a fresh user would need the already-running external provider: observed client/service + Cove .45 quiet private commit ~242 MiB combined, vs .44 approximately 37.75 MiB alone. For someone already running Everything, its memory is a preexisting cost. No-match queries correctly fell through to Windows Search (16/16), with p50 154.30 ms vs 124.52 ms with the same binary's provider disabled.

### Validation and safety
.43 all 55 portable suites, timer tests, native and production checks passed; live media worker observed playback progress, performed one same-recording bounded seek, and successfully restored approximately natural playback position. Calendar actual weather footer checked rendered wide/narrow. .44 same baseline and full native tests plus staged fixture passed. .45 56 portable suites plus native and production checks passed after the unchanged window retry (one intermittent compositor assertion) and pre-created synthetic IPC corpus (initial freshly created corpus not yet indexed in the short readiness window; same strict probe later passed). Original failures and final passes retained in the private build's acceptance log. The installed application and user data remained unchanged. These measurements were made on the private test candidates before public asset substitution; the public executable is built separately from corresponding public source.

All timings are descriptive of this machine, this short workload and these conditions, not universal claims. For a future combined build, retain .44 staged results and consider optional Everything for expanded file coverage only after merging/fallback preserves already-indexed matches. Never make it a mandatory dependency merely for speed.


## Follow-up against 0.5.40 RC
Same production worker harness, two alternating passes of two rounds: 24 app, 8 settings and 20 indexed shortcut trials per build. App first expected result p50 128.77 to 0.462 ms (~279×); settings 138.36 to 0.465 ms; indexed public shortcut 128.61 to 125.00 ms. These are worker timings, not keyboard-to-screen timings. Raw follow-up files were not included in the archived evidence.

# Cove 0.5.44

Windows 11 x64 release, unsigned. Extract into a new folder; existing installations are never overwritten.

- Search: immediate warm application and settings matches, indexed filename enrichment, scope prefixes, website shortcuts, native file icons, keyboard editing, recent searches, and global Win+Alt+F. No independent index or new service.
- Shelf: Clipboard opens first; distinct Saved view, pause capture, type filters, stable counts, previews, source icons, drag selection and autoscroll. Quick notes live in Now.
- Go: editable web shortcuts, drag reorder and local custom images; generic initials/globe for other providers and the authorized Hugging Face mark.
- Now and Today: playback seek corrections, calendar/weather alignment, live clock and date, timer step corrections, centered completion cues.
- Controls and Dashboard: useful system actions, configurable resource trends and direct preferred Task Manager access. Native Windows flyouts remain the fallback.
- Polish: reordering cues, compact filters, theme and settings navigation, caret/focus behavior, finite animations, and quieter rendering. All prior installation and privacy safeguards remain.

Benchmarks: [full hardware-specific report](https://github.com/Pindi-Praneeth/Cove-Windows/blob/main/docs/benchmarks/0.5.44/REPORT.md). On the tested laptop, the .44 production search worker delivered warm app matches in 0.45 ms median vs 129.32 ms in .43; indexed shortcut matches took 126.23 ms median. These are worker timings, not complete UI latency. Everything and Switchblade experiments are documented but not dependencies or bundled code. Public source excludes privately supplied provider logos; local icon choice remains available. Hosted Windows CI validates the public release.

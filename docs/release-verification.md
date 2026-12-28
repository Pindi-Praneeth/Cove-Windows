# Release verification — 0.5.30 RC
- Build source revision: `9bc34276d98892569a09507b5b62d4d601d2d320` (private development history preserved separately).
- Windows CI run #106 completed successfully on December 27–28, 2026; exact artifact digest: `27479c3233168b8e70bcf9fd14af07cf6764a91c0b1be9fd51b83d412b0e85dd`.
- Portable executable is unsigned Windows x64. Matching corresponding source is supplied in the public repository snapshot; compiled sources, resources, native test inputs and build scripts are unchanged from the producing revision.
- Portable archive: `Cove-0.5.30-rc-9bc34276d988-win-x64.zip`, 3,858,063 bytes, SHA-256 `a45805a68521c08b4a793f5b48590da48ae0db38c1cfa461896f228254a076e6`.
- All 36 portable test suites, native regression checks, real HWND geometry/ownership, seven-DPI corner coverage, widget scroll/morph/theme tests, timer and Shelf checks, installer integrity, rollback, and idle fixture passed.
- Controlled hosted Windows VM idle: 300.101s, 0.0 process CPU seconds, 11.91 MiB peak private committed, 9.18 MiB peak working set. GPU and actual physical frame pacing were not measured.
- User accepted the consolidated build on native Windows; individual hardware/media/device combinations remain unverified. No signed-release or security-certification claim.

[Validation record](evidence/VALIDATION.txt) · [Performance report](evidence/PERF-REPORT.json) · [Motion trace](evidence/MOTION.csv).

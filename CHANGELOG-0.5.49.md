# Cove 0.5.49

A stable Windows 11 x64 update, following 0.5.44.

## What's improved
- Radio state refresh is demand-driven; stale callbacks are rejected.
- Shelf loads saved items with fewer intermediate allocations and visits only visible rows during layout. Existing saved data and clipboard behavior are preserved.
- Compatible image decodes write into WIC-owned bitmap memory; the original path remains a fallback.
- The closed mixer avoids enumerating audio sessions for saved empty groups while retaining pending cleanup and assigned applications.
- Consistent Controls interaction styles and coherent cursor sampling across the floating-island reveal gap.
- The fast 0.5.44 app and settings search is retained unchanged. No new indexing service or runtime.

The optional GPU snip preview remains experimental and off by default; actual screen acquisition and physical latency were not certified. The normal capture path remains unchanged. The Launch and Search shortcuts retain the owner-supplied recreated icons, exact local host matching, readable dark-mode backing where needed, and custom local image choices. See LICENSES/Launch-AI-marks.md for provenance and third-party trademark notices.

## Performance and verification

See [benchmark methodology and limits](docs/benchmarks/0.5.49/REPORT.md). The public Windows build is packaged only after the existing native, portable, window, Shelf, timer, installer and 300-second idle checks pass. Laptop and synthetic research figures are not public CI measurements or battery-life claims.

## Download and upgrade
Unsigned Windows 11 x64. Verify SHA-256 against the release's SHA256SUMS.txt; extract to a new folder or use the per-user installer. Exit your previous Cove before starting. Keep the old version for rollback. Matching GPL-3.0 corresponding source is included. Do not disable Windows security.

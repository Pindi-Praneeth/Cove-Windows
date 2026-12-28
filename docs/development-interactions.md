# Development interaction checks

Based on #67 and the drawer correction at 54132ec. Keep the existing icon, onboarding, Find scrolling, Scenes, performance rails, full Orbit, compact Now tasks, capability-aware media buttons, startup Shelf preference and neutral capture cue.

## Shelf

* An eligible HTTPS link copied with HTML while capture is enabled can offer **Read copied details** in the card menu and expanded action bar. This reads only on request. The original card, provider badge, clipboard owner, Open, clean copy and exact paste keep their existing meanings.
* Matching CF_HTML SourceURL permits a title and description. A single exact link fragment can supply its plain label. Both say **Copied HTML**. Metadata stays in memory. A duplicate replaces previous details. A changed clipboard, disabled capture, private format or removed card invalidates the request.
* No website request, DNS, image download, HTML rendering or background preview worker. The existing HTTP helper does not pin its validated endpoint. A cancellable Windows resolver, pinned TLS connection, bounded response and shutdown tests are still required before a public website fetch can ship.
* Run tests/link_preview.cpp with synthetic payloads. On Windows also verify a clipboard change during delayed rendering, privacy toggle, deletion, duplicate, restart, narrow menus and exact paste using a fixture producer.

## Dashboard

* **Customize → Resource Spotlight** adds an Insights switch. Overview, editor, another page, transition, overlay, screen lock, display off and drawer close release demand. The original sections, detail IDs, layout size and default view remain. Reset clears optional insights.
* Spotlight uses one existing worker and one grouped snapshot. CPU is share of all cores. RAM is private working set across every group, including groups outside the CPU shortlist. A click opens System. Spotlight alone requests neither GPU nor ping. Two seconds between steady samples, four-second display expiry.
* Run dashboard_insights_test and DashboardClickChecks. Verify rapid close/reopen while priming, real grouped names, keyboard labels and quiet idle on Windows.
* **Attention** is independently off by default. Memory must reach 90% for 10 seconds and recover at 85% or lower for 5 seconds. Storage uses the local Windows drive cache. Battery uses the existing low threshold and confirmed AC state. Unknown and pending values never produce an all-clear. No alerts outside the card. Memory opens System, storage and power open their Windows settings on click. Network is omitted because the existing online flag also represents unknown readings.
* Run attention_policy_test. Review DashboardInsights at 760×300, narrow 400×660 and side navigation 900×338. Fixtures inject synthetic leaders and a storage warning.

## Screen Time

Dashboard → Customize → Screen Time → **Start fresh** creates a new encrypted daily store only if none exists. **Continue saved** reads the existing encrypted totals. Both explicitly opt in for this launch; Cove begins off after each restart. Pause and Resume reset the time baseline. Off and clear / Clear saved needs confirmation, stops tracking first and removes the daily store. Widgets, backup import and preference resets cannot grant consent.

Only the existing model tick samples activity. The old feed sampler, hourly file loader and writer are removed. Keep up to seven local civil days in memory, 128 app basenames per day. Exclude lock, disconnect, sleep, dark display, five-minute idle, unresolvable foreground, Cove, shell and unsafe desktop. Drop intervals across app or day changes, long gaps or clock jumps. No hourly records. The temporary Windows process-image buffer is cleared after basename extraction.

Daily totals are DPAPI-encrypted for the current Windows user at a separate local `Cove/screentime-daily.v1` path. Saves batch approximately once per minute while active and on pause or exit; failed saves pause tracking with an error. A successful commit taking at least 100 ms also pauses tracking rather than continuing automatic writes; Resume is explicit. There is no hard timeout for the first slow operation. Only the last seven civil days are retained on active advance or Continue; the encrypted file is intentionally not opened or pruned when Cove is off. A crash may lose unsaved recent increments. Fresh refuses to replace any existing file. A corrupt or unreadable file is retained until explicit Clear saved. Never read, import or remove legacy `screentime.txt`. Before rollback remove Screen Time and Daily totals widgets, because older binaries can resume implicit tracking and use old hourly data. Windows native DPAPI, no-follow paths, failed replacement, restart consent and actual responsiveness remain release gates.

## Completion

Only first-run Tour Done, a naturally expired countdown and a naturally ended work block qualify. No effect on skip, replay, manual stop, restored expiry or break. Six accent strokes use the existing header divider or notice for 640 ms. Reduced motion and high contrast get a static cue. Existing notification behavior stays intact. No new sounds, popups, timers or focus changes.

Run screen_time_test, completion_test, the existing timer suite and native Dashboard, WIC, focus and tour checks. Windows session transitions, runtime costs, actual render review and rollback remain manual gates.

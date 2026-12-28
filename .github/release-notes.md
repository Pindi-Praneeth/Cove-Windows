# Cove 0.5.30 RC

All 0.5.29 physical-feedback fixes plus a fixed gutter for the All Preferences scroll rail. One consolidated private acceptance candidate.

# Cove 0.5.29 RC

Final physical acceptance polish: separate widget scroll rail from card content and use the approved transparent crimson tray identity on both taskbar themes. Rounded drawer contour refinement, notices aligned to attached or floating islands, themed widget selector and single-owner widget detail transitions. No media or lyrics changes. Private acceptance build.

# Cove 0.5.28 RC

Dashboard now offers Overview and the existing personal widget workspace with a remembered default. Clean visible song labels; underlying media and lyrics identification stays unchanged. Private acceptance build.

# Cove 0.5.27 RC

Crimson & Pearl app identity, light and dark tray marks, and the corrected media source chooser hover. Private acceptance build; no public release yet.

# Cove 0.5.13 RC

Physical editor acceptance corrections: retain compositor content during material/profile transitions, replace catalog page arrows with a draggable row scrollbar, remove idle Bluetooth motion in favor of actual operation feedback, and propagate appearance updates to visible widgets without waiting for the one-second tick. Preserve #82 for rollback.

# Cove 0.5.12 RC

Consolidated corrections for physical acceptance: theme precedence and material transitions, Find keyboard ownership and dismissal, island editor exit and foreground-context profile handoff, and interaction-aware Bluetooth orbit motion. Preserve 0.5.11 for rollback; physical acceptance remains a release gate.

# Cove 0.5.11 RC

Focused safety changes following independent review: local-only game art, protected clip staging and original recovery, stricter clipboard capture lifetime and copied-details invalidation, explicit weather permission, deferred Wi-Fi Settings and display handoffs, and deliberate keyboard focus. Private candidate; verify on Windows before production use.

# Cove 0.5.10 RC

Deferred Settings handoff and reentrant frame protection, restored keyboard navigation, steadier theme picker, single Bluetooth orbit, consistent dashboard customization, and qualified drag context. Build #77 passed Windows CI; physical acceptance pending.

# Cove 0.5.9 RC

Local clipboard source app labels/icons, separate link destination badges, duplicate source update, and image thumbnails.

# Cove 0.5.8 RC

Safety and resource-efficiency corrections; preserve previous releases for rollback.

# Cove 0.5.7 RC

Refined source attribution and local vector cues, media-session and artwork ownership, a responsive Now player, a compact guide within the existing header, bounded completion feedback and opt-in Screen Time estimates with explicitly resumed or cleared, encrypted local daily totals. No remote website fetching or new branding; preserve #69.

# Cove 0.5.5 RC

A roomier Now agenda, Previous in the music widget, reliable initial-tab selection, local source badges in Shelf and a quiet text-only acknowledgement after a newly captured clipboard item. Existing icon unchanged. This private candidate requires Windows CI and physical acceptance; retain #66 as rollback.

# Cove 0.5.2 RC

Theme previews adapt to narrower windows. Collections have roomier actions, keyboard paging and clearer screen reader names. Cached lyrics appear as soon as you switch songs.

# Cove 0.5.1 RC

Quick Shelf restores your open or pinned drawer at its original page. Paste falls back to manual use if the focused control or clipboard changes, or shortcut keys are still held. Shelf loading also rejects unknown format versions and ignores invalid collection IDs.

# Cove 0.5.0 RC

A new visual Shelf with collections, source filters and keyboard retrieval. Open Quick Shelf near your pointer with an optional shortcut. Per-monitor placement, curated appearance previews with Apply or Revert, and replayable first-run tour round out this release. Your existing preferences and original files are preserved; clipboard history remains optional and local.

This is a private test candidate. Keep 0.4.4 as rollback; new collection metadata requires backing up Cove's local data before opening an older writer.

# Cove 0.4.1 release candidate

- Compact timing-only pill over apps; preserve the configured anchor.
- Placement and Live views are distinct. Selected dormant widgets remain draggable in Placement; media and live lanes retain their roles.
- Activated lyrics can expand to the measured line width within screen and 800-DIP bounds.
- Optional Music adaptive theme follows album cover colors without changing your saved theme.
- New task and Quick note composers replace redundant Find/Player quick actions. Playback events refresh the player without waiting for large cover metadata.
- Windows CI required; real media control latency, physical drag placement and mixed-DPI/glass behavior still need manual validation.

# Cove 0.4.0 release candidate

- The supplied Cove logo is embedded in the application and tray. One dashboard editor; no conflicting legacy tile view.
- Desktop and Over apps retain independent island layout, pin visibility, lyrics and media selections. Floating controls are responsive and update only when their visual state changes.
- Settings search opens the relevant Activity, Media or Modules section. Compact Shelf drop has contextual guidance, not an unrelated weather shortcut.
- Opt-in compact drop copies to Shelf directly on the visible island; the normal tray path is still available. Glass uses the Windows host backdrop when supported.
- Native Windows regression, installer safety, render review, and an isolated idle measurement are part of CI. Actual laptop hardware, live media, mixed-monitor DPI and physical input still need acceptance testing. This is a private release candidate, not a public production release.

# Cove 0.3.7 preview

State-based floating widget refresh, timely CPU/RAM for the Performance pin, inactive cover cleanup, and a controlled idle CI measurement.

# Cove 0.3.6 preview

Cove logo, single dashboard editor, glass-edge alignment, copy-only compact drop and floating rendering resource reuse.

# Cove 0.3.4 preview

Context-faithful Desktop/Over apps island editor, independent app shape and material, stable live lanes, full scrolling preferences, more readable controls and edge-docked floating widgets. Existing preferences migrate without overwriting desktop configuration. Prior CI-verified version 0.3.3 is preserved. Windows automated and physical acceptance checks remain distinct.

# Cove 0.3.3 preview

This is an identity, layout and rendering refinement, not a rewrite. Existing user settings and GPL-3.0 attribution remain intact. The dashboard height now governs normal tabs, navigation remains fixed, content dissolves between views, and the compact island uses Windows compositing when Glass is selected. All preferences uses the Cove visual treatment; inherited hover diagrams are no longer presented. Floating widgets have their own consistent controls and fade.

Manual acceptance: check real app-window glass with transparency enabled, 175% display scaling, tab transitions, pin animations and each timer independently. Previous release is preserved.

# Cove 0.3.2 preview

- Desktop retains selected widgets and saved width while music and timers coexist; app island uses compact media and active timing indicators.
- Direct pin actions, smaller float cards, dashboard without redundant action strip.
- Settings group tabs and whole-row navigation keep input targets clear of the footer at high DPI.
- Existing saved layouts, timers, optional modules, lyrics and reduced motion remain.

Manual testing: check desktop with music + timer + focus; switch into applications and return without moving the saved anchor; check pin / unpin, independent stopwatch, layout and material editing, settings groups at 175% DPI, and tray transitions. Previous verified ZIP remains rollback.

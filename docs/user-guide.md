# Cove user guide

Applies to Cove 0.5.49. Timer and focus completion notices follow the island’s attached or detached presentation; Windows remains the fallback when Cove cannot show a notice. [Manual acceptance checklist](0.5.26-acceptance.md) and [README](../README.md) distinguish verified functionality from physical-device acceptance.

## Open and customize

- Hover the configured edge to reveal the compact island; click it to expand the selected initial page. The default opening shortcut is **Win + Alt + C**; the tray menu also exposes settings and exit.
- Right-click the island to edit it. Choose **Desktop** or **Over apps** before changing the selected widget layout or style. Use **Full catalog** for the richer widget selection and an idle layout for placing dormant widgets. The clock, media and active timings keep their logical groups.
- Drag the grips to resize or adjust curve, drag the body to move, and pull away from the edge to detach where supported. **Done** saves the staged edits; **Esc** cancels.
- In the island editor, **F2** enables keyboard editing. Arrows resize, **Ctrl + arrows** adjust curvature, **Shift + arrows** move, **Ctrl + Z / Ctrl + Y** undo/redo, and **Ctrl + Enter** saves.
- Right-click an independent floating widget to pin, edge-hide or hide it; hover a collapsed edge indicator to reveal it.
- Use **Settings** for appearance, layout, motion, features, openings/shortcuts and system options. Search for a detailed preference or open **All Preferences**. Motion choices and reduced-motion preferences are respected by several views. Choose **Follow Windows** for automatic light/dark style; manual looks can override it. Choose **Appearance > App icon** (Black or White) without changing the app theme; the transparent crimson tray mark automatically adapts to the Windows taskbar. The app icon applies to Cove windows and the Cove-owned Start menu shortcut, not to the tray or the fixed icon embedded in the executable. Existing pinned or external shortcuts may retain cached icons.
- Style slots save appearance, colors and relevant style options. Copy/Paste Style exchanges a small style code, not your tasks, personal files or Shelf contents. Report unexpected theme flicker as a regression.

## Navigation and work

The six regular destinations are Now, Today, Shelf, Controls, Dashboard and Scenes. Find and Settings are available in the header. Horizontal is the supported drawer layout for this candidate; a supported wide layout can use side navigation. The experimental Vertical option is held back. Keyboard navigation is available when Cove has focus. Report any loss of navigation after returning from another application as a regression.

**Now** contains your live media and timing sessions, a glance at the calendar and tasks and editable shortcuts. Start timers, focus or stopwatch from their tools. A paused stopwatch can be resumed. End/reset and pause/resume are separate actions.

**Today** displays month/week navigation, the selected day's calendar agenda and your task list. Calendar details manages account links; an event creation action can open Google Calendar in your browser. Use the task composer to add entries.

**Shelf** accepts ordinary files, copied images, links and text when allowed, plus notes typed in the app. **Saved** holds manual additions, collections, notes, pinned cards, and older items whose origin cannot be established. **Clipboard** shows new automatically captured items until they are deliberately saved. Pause capture from either view; no clipboard data is read by automatic capture while paused, and re-enabling does not import the clipboard already present. Existing retention preferences continue to apply. Search and filter cards; collections help you organize items. The card footer has Preview and hover Remove controls. Expanded Preview retains details omitted from the compact cards. A card can reference a file without owning it. **Remove card** does not delete an ordinary referenced file. Explicit Move or other file actions are separate. A cross-volume Move is not transactional; if an error occurs, verify both locations. Cove deliberately refuses unsupported or ambiguous moves (links, extra streams, EFS, multiply linked files, and other unsafe cases); use Explorer for those. Partial recovery output can remain.

**Search** (formerly Find) searches local app shortcuts, installed packaged apps, selected Windows Settings destinations, and indexed filenames asynchronously. Normal names work without prefixes; packaged app results may arrive progressively after the first local matches. App icons use existing Windows artwork when available. Win+Alt+F opens Find directly by default (configure or disable in Shortcuts). Optional filters: `a: <name>` (app), `s: <name>` (Windows settings), `f: <name>` (file), and `r: <name>` (recent local file); long forms still work. Recent history is only searched explicitly and is not cached. The first explicit application enumeration can take longer. Commands and calculations retain their original behavior; type `file <name>` to expressly search file names; normal words match fast indexed prefixes. Use `contains <text>` for literal substring matching, which can be slower. Paste an absolute local path to find a specific existing file even outside the index. Results depend on Windows indexing coverage; if the provider is unavailable, existing commands and exact paths still work. Cove creates no independent search index, reads no document contents for search, and does not change Windows Search settings. Select a result explicitly or press Enter to open it. Successful file opening dismisses the unpinned drawer; pinned trays stay open. Scrolling within Find keeps the query and current page.

**Go** (formerly Launch) lists editable HTTPS shortcuts and opens them in your default browser. No background website requests or AI integration.

**Controls** offers native Windows controls. Brightness may be unavailable on some displays. Rapid brightness requests are coalesced and confirmed asynchronously; native Windows volume and brightness flyouts are not suppressed. Network/device actions depend on Windows; some actions open Settings. Bluetooth List remains available when Orbit is dense. Earlier versions had an intermittent Wi-Fi Settings handoff failure. Report regressions on your Windows device; verify device-specific behavior before critical work.

**Dashboard** can show System Trends, Session Insight and Device Readiness. Choose **My widgets** to use the existing personal widget workspace as the default Dashboard. **Overview** restores the system dashboard and remembers that choice; Find > Widgets remains a direct entry. Neither choice clears the other view or duplicates widget data. Customize enabled sections and their details. Optional Resource Spotlight shows grouped CPU and private-memory leaders. Attention monitors confirmed memory, storage and battery issues; missing readings are not evidence that everything is healthy. Report any dashboard editor or close-motion regressions.

**Scenes** offers Deep work, Meeting, Cinema and Studio. Start modes are manual by default; available triggers include timing, recording, games and linked calendar meetings. A scene can quiet Cove's alerts, keep the screen awake, start focus or pause playback. Only one scene is active at a time. Ending it releases scene-owned settings or focus state; it does not automatically resume paused media. Scene recipe changes take effect next time. Save Window Layout retains eligible window positions in the current session; Restore Layout tries to reposition windows still available. Save up to eight local apps and folders in a scene's set; **Open set** requires explicit confirmation, automatic triggers do not launch apps, and **Clear set** removes references only.

## Privacy choices

Clipboard history starts off. Explicitly enable it if desired, and choose whether to retain history across restart. DPAPI protects the serialized history and encrypted owned blobs under the current Windows account. It does **not** encrypt referenced original files, guarantee protection of all temporary files, or protect against other software acting as your Windows user. Do not treat Shelf as a password manager. Password-like and private clipboard sources may be excluded, but filtering is conservative rather than a guarantee.

When available, **Read copied details** reads matching current clipboard HTML only on explicit request. It does not fetch a website. The data remains in memory and is invalidated when the copy changes, capture is disabled or the card is removed. Source app and link destination are distinct. The clipboard owner may be unknown or a relay; drag data need not identify its source. An unavailable source is preferable to an invented attribution.

Screen Time (Dashboard > Customize > Screen Time) requires a deliberate opt-in each launch. Start Fresh creates a new local encrypted daily store only if none exists; Continue Saved resumes using the existing stored totals. Pause/Resume control collection; Off and Clear requires confirmation before clearing current saved data. Local totals are estimates and not an exact activity audit. [More about data retention and rollback limitations](development-interactions.md#screen-time).

Weather, lyrics, calendar and network features may perform requests. Weather and automatic lyrics start off. Manual city lookup uses HTTPS. Automatic IP location is separately permitted by existing INI configuration only and uses unencrypted HTTP; disabling permission or clearing the city cancels obsolete lookups. Game artwork uses local launcher/cache images or a picture you choose; Cove does not perform automatic online cover searches. Open-Meteo supplies weather forecasts; optional lyric requests use track metadata. Linked calendar services and network diagnostics require their own setup and permissions. No automatic remote webpage metadata fetch or public update feed is enabled.

## Files, setup and rollback

The executable writes adjacent `cove.ini` and `cove.log` files. Per-user preferences are under `HKCU\Software\CovePreview` and local data under `%LOCALAPPDATA%\CovePreview`. Settings backups can contain task and note content; do not share them without inspecting them first.

The portable ZIP is the recommended distribution. It is unsigned and contains one executable and required notices. Start with Windows is separately optional; normally a Start menu shortcut and notification handler can be registered. Turn off Start with Windows before removal, exit Cove, and remove the app folder and its optional shortcut only if you intend to. This is not a full uninstall or data-erasure process; saved user data stays in place.

The developer-source `Install.ps1` is an optional side-by-side installer for a prepared distribution with its required executable, docs and licenses. It is not included in the portable ZIP. It stages files, verifies them and refuses an existing destination. See the [script](../Install.ps1) for the required files rather than assuming it works directly in the source archive.

For an update, keep the existing folder intact and extract to a new location. Settings persisted per user may still be shared across versions. Older builds can read the extended Shelf records, but may omit new provenance markers when resaving; such cards will subsequently appear in Saved rather than Clipboard. Preserve a copy of the current encrypted history before rolling back if that distinction matters. For rollback, exit the newer build and run a preserved known build; review recovery folders and older-version risks. In particular, prior releases before the explicit Screen Time consent changes may resume older implicit activity tracking, so remove Screen Time and Daily Totals widgets before rolling back to those versions. Do not delete or overwrite history/recovery files just to retry an installation.

## Troubleshooting

1. Confirm whether Cove is running in the system tray. Exit an old copy before starting a different build.
2. Confirm the exact binary name and version. If a shortcut is already taken, change its configured hotkey rather than forcing global hooks.
3. For a disappearing or incorrectly animated island, report layout mode, pin/hover state, monitor, scaling and active tab.
4. For media controls, record the provider/application, whether playback was active and the control pressed; avoid sharing privately identifying song history where not needed.
5. For Shelf attribution, use harmless test text or files and distinguish Ctrl+C and drag-and-drop. Include the source app and displayed label, but not your actual clipboard data.
6. For a crash, preserve the exact version and sanitized exception code/module offset from `cove.log`. Do not send entire crash dumps, log files or settings backups to a public issue.

[Report a bug or contribution](../CONTRIBUTING.md) · [Security reporting](../SECURITY.md).

## 0.5.37 changes

Find ranks normal queries across local apps, Cove actions, Windows settings, saved Launch websites and indexed files. The result label distinguishes types. Website shortcut search uses saved local entries only; no automatic remote icon lookup. In Launch edit mode, drag an item to preview its placement and release to commit. In Shelf grid or a file stack, drag from empty space to select a rectangle of cards. Existing notes remain available; the redundant quick-note creation button is removed.

## 0.5.38 changes

Editing fields support cursor movement, click-to-position and selection, with explicit refocus after switching windows. Launch's edit screen has Auto (local badge), Initials, Globe and Image (local PNG/ICO) choices. Custom images are embedded only when saved; no online favicon lookup. Shelf Select mode starts selection from cards or empty grid space; drag to the top/bottom to auto-scroll. In the optional native Capture page, choose Area or Screen; the latter starts screen-selection mode, then click the desired monitor. The native Windows Snip quick action remains unchanged when Capture is off. Notifications mirror newer Windows notices without maintaining a separate persistent history. Complex widget-detail text forms and screenshot annotation editors retain their existing controls.

## 0.5.39 changes

Internal editor Save and Done keep the drawer open. Outside activation and explicit dismissal remain available. Find's empty screen has five compact actions and safe, session-only recent queries with Clear; clicking a recent reruns the query. File results use real static Windows association icons where available and never generate document thumbnails. Launch Edit supports dragging or Ctrl+Up/Down on a selected shortcut; custom icon choices remain, plus a permitted local Hugging Face provider mark. Dashboard Customize > Large charts offers a four-chart grid. Controls Performance has a configurable third meter and a Performance settings entry to choose a local preferred manager .exe (Windows Task Manager fallback). Notifications still rely on Windows database/WAL change delivery, and the periodic safety check remains unchanged.

## 0.5.44
Search publishes warm app and settings results before completing file search. The final ordering and cancellation rules remain the same. See the [benchmarks](benchmarks/0.5.44/REPORT.md). Long-press navigation to reorder; Clipboard opens first in Shelf. Quick notes belong to Now.

## 0.5.49
The fast Search behavior is unchanged. Shelf loading, resource demand and floating island reliability are improved. The standard snip path remains the default. See [release notes](../CHANGELOG-0.5.49.md).

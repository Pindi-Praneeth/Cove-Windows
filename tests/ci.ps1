# Reusable clean-build, test and package entry point for Windows x64.
[CmdletBinding()]
param([string] $OutputDirectory = (Join-Path $PWD 'ci-artifacts'),[string]$Baseline='')
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if (Test-Path -LiteralPath $OutputDirectory) { throw 'Use a fresh artifact directory.' }
$output = [System.IO.Path]::GetFullPath($OutputDirectory)
Push-Location -LiteralPath $root
try {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (!(Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio Installer/vswhere is missing.' }
    $vs = & $vswhere -latest -version '[17.0,18.0)' -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($LASTEXITCODE -ne 0 -or !$vs) { throw 'VS 2022 C++ x64 toolchain not found.' }
    & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
    if (!(Get-Command cl.exe -ErrorAction SilentlyContinue)) { throw 'MSVC environment not initialized.' }

    & .\build-custom.cmd
    if ($LASTEXITCODE -ne 0) { throw 'Production build failed.' }
    & .\test-native.cmd
    if ($LASTEXITCODE -ne 0) { throw 'Native regression checks failed.' }
    & .\build\checks.exe --find-offscreen
    if ($LASTEXITCODE -ne 0) { throw 'Offscreen Find and rapid-tab checks failed.' }
    & .\build\checks.exe --find-interaction
    if ($LASTEXITCODE -ne 0) { throw 'Find interaction regression failed.' }
    # The ordinary native run renders offscreen; explicitly exercise real HWND ownership and geometry.
    & .\build\checks.exe --window
    if ($LASTEXITCODE -ne 0) { throw 'Native window interaction checks failed.' }
    & pwsh -NoProfile -File tests\run.ps1
    if ($LASTEXITCODE -ne 0) { throw 'Deterministic timer checks failed.' }
    # Portable pure logic used directly by the native UI. Compile with MSVC as well.
    foreach ($test in @('monitor_placement_test','shelf_meta','shelf_filter_layout_test','link_preview','lyric_handoff_test','shelf_provenance','initial_tab_test','launch_links_test','side_island_placement_test','lyric_preload_test','shelf_thumbnail_policy','now_tasks_layout_test','present_motion_test','find_results_layout_test','indexed_find_policy_test','pin_rail_test','bt_orbit_layout_test','bt_orbit_motion_test','editor_context_test','pin_media_controls_test','shelf_capture_cue','dashboard_insights_test','attention_policy_test','media_session_policy_test','media_art_gap_test','screen_time_test','completion_test','now_media_layout_test','screen_time_daily_test','safety_test','game_art_policy_test','weather_request_policy_test','appearance_policy_test','stage_cover_motion_test','weather_landscape_motion_test','calendar_layout_test','interaction_motion_test','audio_signal_test','render_idle_policy_test','brightness_request_policy_test','find_rank_test','find_web_test','launch_drag_policy','find_result_visual_test','find_icon_size_test','find_file_icon_policy_test','snip_action_layout_test','launch_icon_policy_test','text_entry_test','field_layout_policy_test','notice_policy_test','find_landing_test','shelf_serialize_escape_test','shelf_parse_spans_test','radio_demand_policy_test','primary_nav_order_test','hover_intent_test','shelf_visible_rows_test','control_component_policy_test')) {
        if (!(Test-Path -LiteralPath ("tests/" + $test + ".cpp"))) { throw "Missing 0.5.0 test: $test" }
        & cl.exe /nologo /std:c++20 /W4 /WX /EHsc /utf-8 /DNOMINMAX /Isrc "/Fo:build/tests/$test.obj" "/Fe:build/tests/$test.exe" "tests/$test.cpp"
        if ($LASTEXITCODE -ne 0) { throw "Test compilation failed: $test" }
        & (Join-Path $root "build/tests/$test.exe")
        if ($LASTEXITCODE -ne 0) { throw "Test failed: $test" }
        Write-Output "$test passed"
    }

    # Real Windows Search worker: synthetic filename, exact local test path,
    # cancellation/reuse. An unindexed runner is an explicit supported fallback.
    & cl.exe /nologo /std:c++20 /EHsc /MT /W4 /WX /permissive- /utf-8 /DNOMINMAX /Fo:build\indexed_find_native_test.obj /Fe:build\indexed_find_native_test.exe tests\indexed_find_native_test.cpp release\obj\indexed_find.obj release\obj\indexed_find_catalog.obj uuid.lib ole32.lib oleaut32.lib shell32.lib user32.lib shlwapi.lib
    if ($LASTEXITCODE -ne 0) { throw 'Indexed Find native test compilation failed.' }
    & (Join-Path $root 'build/indexed_find_native_test.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Indexed Find native regression failed.' }

    # Staged-search regression uses the production worker with a deterministic provider fixture.
    & cl.exe /nologo /std:c++20 /DCOVE_FIND_FIXTURE /O2 /EHsc /MT /W4 /WX /permissive- /utf-8 /DNOMINMAX /Isrc /Fo:build\ /Fe:build\indexed_find_staged_test.exe tests\indexed_find_staged_test.cpp src\indexed_find.cpp src\indexed_find_catalog.cpp uuid.lib ole32.lib oleaut32.lib shell32.lib user32.lib shlwapi.lib
    if ($LASTEXITCODE -ne 0) { throw 'Staged Find fixture compilation failed.' }
    & (Join-Path $root 'build/indexed_find_staged_test.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Staged Find regression failed.' }

    # Exercise the packaged executable, including genuine OLE Shelf operations
    # in the production verification profile (isolated temporary files only).
    foreach ($mode in '--verify-window','--verify-shelf') {
        $fixture = Start-Process -FilePath (Join-Path $root 'release\Cove.exe') -WindowStyle Hidden -ArgumentList $mode -PassThru
        if (!$fixture.WaitForExit(30000)) {
            Stop-Process -Id $fixture.Id -ErrorAction SilentlyContinue
            throw "Timed out in $mode."
        }
        if ($fixture.ExitCode -ne 0) { throw "$mode exited with $($fixture.ExitCode)" }
        Write-Output "$mode passed"
    }

    $version = [regex]::Match((Get-Content -LiteralPath 'src\version.h' -Raw), '(?m)^#define\s+APP_VER_STR\s+"([0-9A-Za-z.-]+)"').Groups[1].Value
    if (!$version) { throw 'No valid application version found.' }
    $commit = (& git rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0 -or $commit -notmatch '^[0-9a-f]{40}$') { throw 'Could not resolve source commit.' }
    $short = $commit.Substring(0, 12)
    $prefix = "Cove-$version-$short-win-x64"

    [void][System.IO.Directory]::CreateDirectory($output)
    $motion = @(Import-Csv -LiteralPath 'build/motion.csv')
    if ($motion.Count -ne 12) { throw 'Missing animation distributions.' }
    foreach ($row in $motion) {
        if ([int]$row.count -lt 1 -or [double]$row.p50 -gt [double]$row.p95 -or [double]$row.p95 -gt [double]$row.p99 -or [double]$row.p99 -gt [double]$row.max) {
            throw "Invalid animation trace for $($row.phase) $($row.metric)"
        }
    }
    Copy-Item -LiteralPath 'build/motion.csv' -Destination (Join-Path $output 'MOTION.csv')
    & (Join-Path $PSScriptRoot 'perf-idle.ps1') -Executable (Join-Path $root 'release\Cove.exe') -Report (Join-Path $output 'PERF-REPORT.json') -Baseline $Baseline
    $work = Join-Path ([System.IO.Path]::GetTempPath()) ("CoveCI-" + [guid]::NewGuid().ToString('N'))
    [void][System.IO.Directory]::CreateDirectory($work)
    $stage = Join-Path $work 'package'
    $install = Join-Path $work 'install'
    [void][System.IO.Directory]::CreateDirectory($stage)
    [void][System.IO.Directory]::CreateDirectory($output)
    Copy-Item -LiteralPath 'release\Cove.exe' -Destination $stage
    foreach ($name in @('Install.ps1','README.md','STATUS.md','LICENSE','LICENSES')) {
        Copy-Item -LiteralPath $name -Destination $stage -Recurse
    }
    if (Test-Path -LiteralPath 'PROGRESS.md') { Copy-Item -LiteralPath 'PROGRESS.md' -Destination $stage }
    $packageFiles = @('Cove.exe','README.md','STATUS.md','LICENSE')
    if (Test-Path -LiteralPath (Join-Path $stage 'PROGRESS.md')) { $packageFiles += 'PROGRESS.md' }
    $packageFiles += @(Get-ChildItem -LiteralPath (Join-Path $stage 'LICENSES') -File | ForEach-Object { Join-Path 'LICENSES' $_.Name })

    # Test only a fresh disposable destination, never the real install path.
    & (Join-Path $stage 'Install.ps1') -Destination $install -Confirm:$false
    $before = @{}
    foreach ($name in $packageFiles) {
        $installed = (Get-FileHash -LiteralPath (Join-Path $install $name) -Algorithm SHA256).Hash
        $packaged = (Get-FileHash -LiteralPath (Join-Path $stage $name) -Algorithm SHA256).Hash
        if ($installed -ne $packaged) { throw "Installation hash mismatch: $name" }
        $before[$name] = $installed
    }
    $refused = $false
    try { & (Join-Path $stage 'Install.ps1') -Destination $install -Confirm:$false }
    catch { if ($_.Exception.Message -like '*already exists*') { $refused = $true } else { throw } }
    if (!$refused) { throw 'Installer did not refuse replacement.' }
    foreach ($name in $packageFiles) {
        if ((Get-FileHash -LiteralPath (Join-Path $install $name) -Algorithm SHA256).Hash -ne $before[$name]) {
            throw "Existing installed file changed: $name"
        }
    }
    Write-Output 'Installer copy integrity and overwrite-refusal checks passed.'
    # Reproduce the previous failure: Cove.exe copies first, but a locked
    # README fails mid-install. The destination must remain absent and retryable.
    $retryDest = Join-Path $work 'retry-install'
    $locked = [IO.File]::Open((Join-Path $stage 'README.md'), [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::None)
    $failed = $false
    try { & (Join-Path $stage 'Install.ps1') -Destination $retryDest -Confirm:$false }
    catch { $failed = $true }
    finally { $locked.Dispose() }
    if (!$failed -or (Test-Path -LiteralPath $retryDest)) { throw 'Interrupted installer published a partial installation.' }
    if (@(Get-ChildItem -LiteralPath $work -Force -Directory -Filter '.cove-install-*').Count -ne 0) {
        throw 'Interrupted installer left staging files after recoverable failure.'
    }
    & (Join-Path $stage 'Install.ps1') -Destination $retryDest -Confirm:$false
    foreach ($name in $packageFiles) {
        if ((Get-FileHash -LiteralPath (Join-Path $retryDest $name) -Algorithm SHA256).Hash -ne $before[$name]) {
            throw "Retry installation file mismatch: $name"
        }
    }
    # A folder containing existing settings must not be treated as a new install.
    $existing = Join-Path $work 'existing-user-folder'
    [void][IO.Directory]::CreateDirectory($existing)
    Set-Content -LiteralPath (Join-Path $existing 'cove.ini') -Value 'fixture-settings'
    $settingsHash = (Get-FileHash -LiteralPath (Join-Path $existing 'cove.ini') -Algorithm SHA256).Hash
    $refused = $false
    try { & (Join-Path $stage 'Install.ps1') -Destination $existing -Confirm:$false }
    catch { if ($_.Exception.Message -like '*already exists*') { $refused = $true } else { throw } }
    if (!$refused -or (Test-Path -LiteralPath (Join-Path $existing 'Cove.exe')) -or
        (Get-FileHash -LiteralPath (Join-Path $existing 'cove.ini') -Algorithm SHA256).Hash -ne $settingsHash) {
        throw 'Existing user folder was modified.'
    }
    $dry = Join-Path $work 'whatif-install'
    & (Join-Path $stage 'Install.ps1') -Destination $dry -WhatIf
    if (Test-Path -LiteralPath $dry) { throw 'WhatIf created an installation.' }
    Write-Output 'Installer interrupted-copy recovery, retry, settings protection and WhatIf checks passed.'
    # Side-by-side upgrade: preserve and copy only the prior portable INI.
    # Do not modify prior executable/settings (rollback must still work).
    $oldIni = Join-Path $install 'cove.ini'
    Set-Content -LiteralPath $oldIni -Value 'Hotkey = Win+Alt+C'
    $oldIniHash = (Get-FileHash -LiteralPath $oldIni -Algorithm SHA256).Hash
    $oldExeHash = (Get-FileHash -LiteralPath (Join-Path $install 'Cove.exe') -Algorithm SHA256).Hash
    Set-Content -LiteralPath (Join-Path $install 'cove.log') -Value 'never migrate logs'
    $upgrade = Join-Path $work 'upgrade-install'
    & (Join-Path $stage 'Install.ps1') -Destination $upgrade -PreviousInstall $install -Confirm:$false
    if ((Get-FileHash -LiteralPath (Join-Path $upgrade 'cove.ini') -Algorithm SHA256).Hash -ne $oldIniHash -or
        (Get-FileHash -LiteralPath $oldIni -Algorithm SHA256).Hash -ne $oldIniHash -or
        (Get-FileHash -LiteralPath (Join-Path $install 'Cove.exe') -Algorithm SHA256).Hash -ne $oldExeHash -or
        (Test-Path -LiteralPath (Join-Path $upgrade 'cove.log'))) {
        throw 'Side-by-side upgrade did not preserve the source or copied unexpected files.'
    }
    foreach ($name in $packageFiles) {
        if ((Get-FileHash -LiteralPath (Join-Path $upgrade $name) -Algorithm SHA256).Hash -ne $before[$name]) {
            throw "Upgrade package integrity mismatch: $name"
        }
    }
    Write-Output 'Side-by-side upgrade configuration migration, integrity and rollback checks passed.'


    $zip = Join-Path $output "$prefix.zip"
    $portable = Join-Path $work 'portable'
    [void][IO.Directory]::CreateDirectory($portable)
    foreach ($name in @('Cove.exe','LICENSE','LICENSES')) {
        Copy-Item -LiteralPath (Join-Path $stage $name) -Destination $portable -Recurse
    }
    @("Cove $version", "1. Exit old Cove using the system tray icon.", "2. Extract this ZIP into a new folder, not over an earlier version.", "3. Open Cove.exe. It is the only executable.", "Registry preferences are retained. For custom cove.ini settings, copy the old INI into the new folder before first launch; keep old folders for rollback.", "Cove is a GPL-3.0 derivative of Astraeus 2.10.0 by Icetist (modified since December 24, 2026). See LICENSE and LICENSES.", "Matching source: https://github.com/Pindi-Praneeth/Cove-Windows/commit/$commit; exact source package $prefix-source.zip accompanies the build.") |
        Set-Content -LiteralPath (Join-Path $portable 'START HERE.txt') -Encoding utf8
    if (@(Get-ChildItem -LiteralPath $portable -Recurse -File -Filter '*.exe').Count -ne 1) { throw 'Portable package must contain exactly one executable.' }
    Compress-Archive -Path (Join-Path $portable '*') -DestinationPath $zip
    $installerZip = Join-Path $output "$prefix-installer.zip"
    @("Cove $version - optional per-user PowerShell installer", "Extract the complete archive into a fresh writable folder. Exit old Cove using its tray menu.", "Run Install.ps1 in PowerShell from this folder; use -Destination to select a new folder. Existing installations are never overwritten.", "Or launch Cove.exe directly as a portable application. Keep Windows security enabled.", "Matching source: https://github.com/Pindi-Praneeth/Cove-Windows/commit/$commit") |
        Set-Content -LiteralPath (Join-Path $stage 'START HERE.txt') -Encoding utf8
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $installerZip
    $sourceZip = Join-Path $output "$prefix-source.zip"
    & git archive --format=zip --output=$sourceZip HEAD
    if ($LASTEXITCODE -ne 0) { throw 'Matching source archive failed.' }
    # Render outputs are synthetic test data; include only the selected review
    # screenshots so release review covers pixels as well as logic.
    $review = @('900-FinalMediaSeekable.png','720-SearchAppIcon.png','400-AppearanceWhiteAppIcon.png','400-AppearanceBlackAppIcon.png','900-FinalMediaSourceHover.png','400-FinalMediaSourceHoverTall.png','640-FinalMediaSourceHoverCompact.png','400-FinalMediaTallSeekable.png','900-FinalMediaNonseekable.png','900-FinalMediaUnknownTimeline.png','400-FinalMediaTallUnknown.png','400-NowMediaCompact.png','700-NowMediaWide.png','760-NowUnifiedHeight.png','900-TodayUnifiedHeight.png','900-ControlsUnifiedHeight.png','900-DashboardUnifiedHeight.png','900-DashboardReview.png','900-DashboardPersonalWorkspace.png','760-DashboardInsights.png','400-DashboardInsightsNarrow.png','900-DashboardInsightsSide.png','900-DashboardSession.png','900-DashboardSideNav.png','900-ControlsSideNav.png','400-SideNavFallback.png','400-DashboardNarrow.png','760-DashboardEditor.png','400-DashboardEditorNarrow.png','760-DashboardWorkOnly.png','760-CompactTimer.png','760-FocusCustomSetup.png','760-CompactFocus.png','900-CompactFocusSide.png','760-CompactWatch.png',
      '720-ControlsUnavailable.png','720-ControlsAvailable.png','900-ControlsWide.png','400-ControlsNarrow.png','900-TodayReview.png','400-TodayNarrow.png','900-SystemActionsReview.png','900-TimerReview.png','900-ToolsStableFocus.png','900-ToolsStableAlarm.png','900-FindReview.png','900-FindBrowse.png','900-FindScrollEnd.png','400-FindScrollEnd.png','520-BluetoothOrbitStart.png','520-BluetoothOrbitEnd.png','250-BluetoothOrbitStart.png','250-BluetoothOrbitEnd.png','660-BluetoothOrbitStart.png','660-BluetoothOrbitEnd.png','175-AcceptanceCornersScan.png',
      '720-NowEdit.png','400-NowEditNarrow.png','720-NowAltShortcuts.png','720-NowReview.png','700-NowActiveCompact.png','700-ControlsCompact.png','island-100-dark-1.png','island-100-dark-2.png','island-100-dark-4.png','island-100-dark-5.png','island-100-dark-6.png',
      '900-Dashboard-light-100.png','900-Settings-0.png','900-Settings-1.png','900-Settings-2.png','900-Settings-3.png','900-Settings-4.png','900-Settings-5.png','400-Settings-0.png','400-Settings-1.png','900-SearchInitialTab.png','400-SettingsInitialTabSelected.png','900-PreferencesCompact.png','400-PreferencesCompact.png','900-PreferencesCompactEnd.png','400-PreferencesCompactEnd.png','400-Settings-2.png','400-Settings-3.png','400-Settings-4.png','400-Settings-5.png','900-SettingsMedia.png','900-SettingsModules.png','400-SettingsModulesNarrow.png','760-SettingsThemes.png','400-SettingsThemesNarrow.png','320-SettingsThemesCompact.png','400-SettingsThemesPreview.png','760-SettingsThemesSelection.png','760-SettingsThemesRevert.png','800-ShelfLibrary.png','400-ShelfLibraryNarrow.png','320-ShelfFiltersCompact.png','800-ShelfCollections.png','400-ShelfCollectionsNarrow.png','800-ShelfCollectionsScroll.png','900-SearchCompactDrop.png','900-SearchIslandLyrics.png','900-Scenes.png','400-Scenes.png','640-Shelf.png','720-Drop.png','400-DropStill.png','900-DashboardProductCompact.png','760-NowCompactProduct.png','700-NowSingleTask.png','400-NowSingleTask.png','700-NowScrolledTasks.png','400-NowScrolledTasks.png','700-NowAgendaThree.png','400-NowAgendaThree.png','700-NowAgendaCompose.png','400-NowAgendaCompose.png','island-100-dark-7.png','island-100-dark-8.png','island-100-dark-9.png','island-100-dark-10.png','island-100-dark-11.png','island-150-dark-12.png','900-SearchMusicAdaptive.png','900-ThemeSelection.png','900-NetworkMetrics.png','720-NetworkMetrics.png','720-DropSuccess.png','320-MixerScroll.png','900-CalendarSpacing.png','400-CalendarSpacing.png','400-FindTextCaret.png','900-CalendarWeatherRow.png','MotionCueMid.png')
    $reviewPaths = @(foreach ($name in $review) {
        $path = Join-Path 'build' $name
        if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing render review: $name" }
        $path
    })
    Compress-Archive -Path $reviewPaths -DestinationPath (Join-Path $output 'UI-review.zip')
    $summary = @(
        "Cove $version", "Source: $commit", 'Unsigned Windows x64 build.',
        'Passed: production MSVC build (/W4 /WX), native regression checks, native window ownership and geometry checks, production window and Shelf verification, deterministic timer checks, controlled idle process fixture (see PERF-REPORT.json), installer integrity, overwrite refusal, interrupted-copy recovery, retry, settings protection and disposable side-by-side INI migration.',
        'MOTION.csv reports animation-enabled frame completion intervals, CPU submission duration and absolute steps on the hosted runner. These are independent of the reduced-motion resource loop and do not measure physical display refresh.',
        'Not verified by this job: physical input, mixed-DPI displays, real media/device integration, actual notifications, sleep/resume, physical long-running performance, or real-profile upgrade migration (use a new folder; in-place installer upgrades are deliberately refused).',
        'Manual: exit old Cove from its tray; extract to a new writable folder. Hover over other apps with no media, playing media, paused media, and an active timer; check single notch, artwork and visualizer, and explicit pin vs hidden. Edit Now shortcuts, type 17 minutes and press Enter, set a 47s countdown and custom focus/break; verify fluid animated opening; check no persistent volume. Open Controls with brightness available/unavailable; check Windows-only popups and stable positions. Pause a stopwatch and resume it from Now; click the single hover summary to open Now and then choose a timed tool; cancel a held click by switching windows and verify no unwanted action. Switch Now, Today, Controls, Tools and back while the panel is opening and fully open; no separate footer or surprise reposition. Confirm one island in default mode and explicitly enabled floating widgets stay independent and only one Scenes entry. Search for Compact Shelf drop and Island lyric size from another settings band; ensure correct band and readable controls. Test Dashboard Customize (one editor only), toggle sections, verify compact timer/focus/stopwatch, narrow layout, Shelf drop in both tray and compact modes, right-click with floating widget docked, glass over moving foreground windows with transparency enabled, both themes, and rollback.',
        '0.5.6 acceptance: enable Resource Spotlight and Attention in Customize, inspect Insights at wide/narrow widths, return to Overview and close the drawer; verify quiet idle, synthetic unavailable readings, and real local device readings without false all-clear. Copy a harmless HTTPS link with matching HTML, explicitly request Read copied details, then change the clipboard, disable capture, retry a duplicate, delete or restart and verify matching-only local behavior. No remote website fetch is enabled.'
    )
    $summary | Set-Content -LiteralPath (Join-Path $output 'VALIDATION.txt') -Encoding utf8
    if ($version -eq '0.5.49') {
        Copy-Item -LiteralPath 'docs/benchmarks/0.5.49/REPORT.md' -Destination (Join-Path $output 'BENCHMARK-REPORT.md')
        Copy-Item -LiteralPath 'docs/benchmarks/0.5.49/RESULTS.json' -Destination (Join-Path $output 'BENCHMARK-RESULTS.json')
        Copy-Item -LiteralPath '.github/release-notes.md' -Destination (Join-Path $output 'RELEASE-NOTES.md')
        Compress-Archive -Path 'docs/benchmarks/0.5.49/*' -DestinationPath (Join-Path $output 'BENCHMARK-EVIDENCE.zip')
    }
    Get-ChildItem -LiteralPath $output -File | Sort-Object Name | ForEach-Object {
        '{0}  {1}' -f (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant(), $_.Name
    } | Set-Content -LiteralPath (Join-Path $output 'SHA256SUMS.txt') -Encoding ascii
    Write-Output "Verified test artifact ready: $prefix"
} finally {
    Pop-Location
}


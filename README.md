<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/branding/readme-banner-dark.png">
    <img src="docs/branding/readme-banner-light.png" alt="Cove — A quiet island for Windows" width="100%">
  </picture>
</p>

<p align="center"><strong>Music, focus, tasks and everything you collect. One island for Windows.</strong></p>

<p align="center">
  <a href="https://github.com/Pindi-Praneeth/Cove-Windows/releases"><strong>Downloads &amp; releases</strong></a> ·
  <a href="docs/user-guide.md">Guide</a> ·
  <a href="https://github.com/Pindi-Praneeth/Cove-Windows/issues">Issues</a> ·
  <a href="CONTRIBUTING.md">Contribute</a> · <a href="#credits-and-license">Credits</a>
</p>

<p align="center">
  <a href="https://github.com/Pindi-Praneeth/Cove-Windows/releases"><img alt="Windows 11 x64" src="https://img.shields.io/badge/Windows-11%20x64-64162d?style=flat-square"></a>
  <a href="LICENSE"><img alt="GPL v3" src="https://img.shields.io/badge/license-GPL%20v3-64162d?style=flat-square"></a>
  <a href="https://github.com/Pindi-Praneeth/Cove-Windows/actions/workflows/cove-windows.yml"><img alt="Windows CI status" src="https://github.com/Pindi-Praneeth/Cove-Windows/actions/workflows/cove-windows.yml/badge.svg?branch=main"></a>
</p>

> **0.5.44** · [Windows releases](https://github.com/Pindi-Praneeth/Cove-Windows/releases) · unsigned x64, optional per-user installer, corresponding source and checksums.

[What changed](CHANGELOG-0.5.44.md) · [Measured search and idle benchmarks](docs/benchmarks/0.5.44/REPORT.md). Warm application results reached 0.45 ms median in the production worker benchmark on one laptop; file results and full UI presentation are separate measurements.

<p align="center">
  <img src="docs/screenshots/02-focus-over-editor.png" alt="Cove's focus timer and quick actions over a sample VS Code workspace" width="100%">
</p>
<p align="center"><sub>Stay focused without leaving your work.</sub></p>

## Built to be there, not everywhere

Keep Cove visible as a small island, open it when you need more, or use independently docked widgets. Set different behavior on your desktop and over open apps. The design is deliberately compact: quick access without another large window.

| | |
| --- | --- |
| **Now** — music, playback controls, timers, stopwatch and focus. | **Today** — calendar, linked events and tasks. |
| **Shelf** — keep files, text, images and links within reach. | **Controls** — volume, brightness where supported, Wi-Fi, Bluetooth and system actions. |
| **Dashboard** — system resources, readiness, local session insights or your saved personal widget workspace. | **Scenes** — opt-in routines for work, meetings, cinema and studio. |

### Designed for your workflow

- Custom themes, typography, subtle motion, independent desktop/app-context behavior, and an Appearance setting for the Crimson & Pearl black/white app icon; the transparent crimson tray mark adapts to the Windows taskbar.
- A flexible tray: pin a widget, tuck it at the edge, or keep it out of sight.
- **Find** for quick commands, shortcuts, calculation and navigation.
- Local music-session artwork and optional matching lyrics. Media depends on the playback application's Windows integration and provider availability.
- Optional features stay intentional. You can leave clipboard history, Screen Time, and remote-service integrations disabled.

## Cove in action

**Music and synced lyrics, right on the island.**

![Cove media player with playback controls, artwork and synchronized lyrics](docs/screenshots/09-media-player.png)

![Compact island showing the active lyric line](docs/screenshots/10-island-lyrics.png)

**Keep related files within reach.**

![A Shelf collection holding three sample project documents](docs/screenshots/03-shelf-collection.png)

| Today — calendar at a glance | Customize your island |
| :---: | :---: |
| ![Cove monthly calendar](docs/screenshots/04-calendar.png) | ![Island widget editor](docs/screenshots/08-island-editor.png) |
| **Find — quick commands** | **Scenes — work routines** |
| ![Find command palette](docs/screenshots/05-find.png) | ![Deep work scene configuration](docs/screenshots/07-scenes.png) |

**Control your devices and see how your system is doing.**

| Bluetooth device orbit | Per-app audio mixer |
| :---: | :---: |
| ![Bluetooth device orbit and connection controls](docs/screenshots/11-bluetooth.png) | ![Audio mixer with application-level volume sliders](docs/screenshots/12-audio-mixer.png) |

![Wi-Fi signal map with one network name redacted](docs/screenshots/14-wifi-redacted.png)

![Dashboard overview with system trends, task progress and focus](docs/screenshots/13-dashboard.png)

**Make Cove yours.**

![Cove's built-in theme picker](docs/screenshots/06-themes.png)

<sub>Actual Windows screenshots using a fictional sample workspace. Third-party music, artwork, lyrics and application marks shown for illustrative purposes belong to their respective rights holders and are not covered by Cove's software license.</sub>

<sub>Media demonstration: <a href="https://www.youtube.com/watch?v=H736aOIHHO8">“Bad News”</a> by Stellar, Black Gryph0n and Baasik (recording ℗ 2026 Greater Boston Records). The screenshots show playback metadata, artwork and lyric display as examples of the user interface; no song audio is distributed with Cove or these silent launch films. Artwork and lyrics remain the property of their respective rights holders. No affiliation or endorsement is implied.</sub>

## Get Cove

| Link | Purpose |
| --- | --- |
| [0.5.31 RC downloads](https://github.com/Pindi-Praneeth/Cove-Windows/releases/tag/v0.5.31-rc) | Portable ZIP, optional installer ZIP, source archive, checksums and release notes |
| [Windows CI](https://github.com/Pindi-Praneeth/Cove-Windows/actions/workflows/cove-windows.yml) | Build and regression verification |
| [0.5.31 RC validation and performance reports](https://github.com/Pindi-Praneeth/Cove-Windows/releases/tag/v0.5.31-rc) | Exact release evidence and limitations; [0.5.30 RC baseline](docs/release-verification.md) |
| [Candidate changelog](CHANGELOG-0.5.31.md) | Versioned changes for this candidate |

Cove is built for **Windows 11 x64**. This release is unsigned. Download from the official repository, verify the published SHA-256 checksum and keep your previous version for rollback. Do not disable Windows security features.

1. Exit any previous Cove instance using its tray menu.
2. Extract the matching portable package to a **new writable folder**.
3. Start `Cove.exe`.
4. Hover or click the island, or use **Win + Alt + C**. Right-click it to customize.

Compatible Windows media, wireless and brightness capabilities vary by device. Windows 10, ARM64 and other operating systems are not currently represented as validated release targets.

## Privacy, by choice

Cove does not require a Cove account. Clipboard history and optional Screen Time are local opt-in features; persisted data uses Windows account-bound protection as described in the [user guide](docs/user-guide.md). Referenced original files are not encrypted by Cove. Don't use Shelf as a password manager.

Weather, lyrics, linked calendar feeds and network diagnostics may contact the relevant service when enabled. Optional weather uses [Open-Meteo](https://open-meteo.com/en/license), whose data is CC BY 4.0; automatic IP-based location is off by default and uses IP-API’s noncommercial HTTP endpoint only if enabled. Prefer setting a city. There is no automatic remote webpage preview fetch for Shelf links. Read the [privacy and safety notes](docs/development-interactions.md) and [security reporting policy](SECURITY.md).

## Built for Windows

Cove is native **C++20 / Win32** using Direct2D, DirectWrite, Direct3D/DXGI and Windows Composition. It is not an Electron wrapper. Expensive work is kept away from interactive rendering where practical, and motion respects the configured accessibility preferences.

**Measured 0.5.31 RC:** 300.005 seconds in a controlled hosted Windows CI idle fixture; 0.0 measured process CPU seconds and 11.96 MiB peak private committed memory (9.49 MiB peak working set). Production build, native regressions, window/Shelf/timer and installer checks passed. Not a claim about laptop battery life, GPU use, active media performance or physical device integration. [Release evidence](https://github.com/Pindi-Praneeth/Cove-Windows/releases/tag/v0.5.31-rc).

### Build from source

Requirements: Visual Studio 2022 Desktop development with C++, x64 Native Tools, Windows SDK and PowerShell 7.

```bat
build-custom.cmd
test-native.cmd
pwsh -NoProfile -File tests\run.ps1
```

The build outputs `release\Cove.exe`. The complete CI gate runs native, portable, production window/Shelf, installer and idle performance verification:

```powershell
pwsh -NoProfile -File tests\ci.ps1 -OutputDirectory .\ci-artifacts
```

The repository includes [source](src/), [test suites](tests/), and [contribution guidance](CONTRIBUTING.md). The CI runner uses synthetic fixture data; physical acceptance is a separate step.

## Help Cove improve

- [Report a bug](https://github.com/Pindi-Praneeth/Cove-Windows/issues/new) with a minimal reproduction, version and Windows/display-scale details. Please redact logs and screenshots.
- [Browse open issues](https://github.com/Pindi-Praneeth/Cove-Windows/issues) or [pull requests](https://github.com/Pindi-Praneeth/Cove-Windows/pulls).
- [Contribute](CONTRIBUTING.md): improvements to Windows behavior, accessibility, tests, usability and documentation are welcome.
- [Report a security concern](SECURITY.md) privately using the documented process; never share an entire clipboard or settings backup publicly.
- [View contributors](https://github.com/Pindi-Praneeth/Cove-Windows/graphs/contributors) for repository contribution history.

## Credits and license

Cove is an independent GPL-3.0 derivative of [Astraeus 2.10.0 by Icetist](https://github.com/Icetist/Astraeus/tree/8c7e6aa2ffa5bd036a3b835eaeec311054f0b518). Much of the native renderer, original platform integration and tooling is inherited from Astraeus; Cove-specific contextual workflows, interface changes and fixes are documented in the changelogs. Cove is not an official Astraeus release or an endorsement by its maintainers.

See [branding notes](docs/branding/BRAND-GUIDE.md), [third-party credits](docs/third-party-credits.md), bundled [license notices](LICENSES/), and the [GNU GPL v3](LICENSE). Matching corresponding source must accompany a binary distribution.

<p align="center"><sub>Made for a quieter, more useful Windows desktop.</sub></p>

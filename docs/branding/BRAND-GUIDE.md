# Cove — Crimson & Pearl
**Identity direction:** the original third sculptural direction: a folded crimson monolith sheltering a floating opal island. The abstract form hints at Cove without forcing literal lettering. It is not a browser swirl, and the mark does not rely on color alone.

## Asset map
| Placement | Asset (repository-relative) |
|---|---|
| Windows app icon | `res/app.ico`, `res/app-white.ico` |
| Windows tray | `res/tray-dark.ico`, `res/tray-light.ico` |
| Editable originals | `docs/branding/source/cove-icon-master.png`, `cove-icon-light-master.png`, optical SVGs; `res/tray-dark.svg`, `res/tray-light.svg` |
| Reproduce icon resources | `python docs/branding/source/build-icons.py --output icon-output` (Pillow and Inkscape; generates separate files for review) |
| Website mark | `docs/branding/cove-mark.svg` and theme variants |
| Website lockups | `docs/branding/cove-lockup-dark.svg`, `cove-lockup-light.svg` |
| Website icon | `docs/branding/favicon.svg`, `favicon.ico`, `apple-touch-icon.png` |
| GitHub banner | `docs/branding/readme-banner-dark.png`, `readme-banner-light.png` |
| Social card | `docs/branding/social-preview.png` |

## Visual language
- Near-black: #191317. Crimson: #64162D. Rose: #BD5675. Pearl: #FFF2E6. White: #F8F5F5. Neutral dark: #1B1A1D.
- Headings and wordmark: Space Grotesk. Use a system sans for interface text unless the existing application has an established type system. Wordmark outlines contain no font dependency.
- The capsule becomes an outlined pearl in the flat colored mark and a solid high-contrast capsule in the tiniest light variant. Keep one-sixth of the symbol's width as clear space. Do not rotate, stretch, add gradients to the flat monochrome mark, or put the graphical name into different shapes.
- Use the sculptural icon for launchers and public-facing visuals; use the flat optical variant at 16–32 px and the transparent crimson optical tray mark at tiny sizes. The central line is omitted in the tray variants for legibility.
- Website direction: quiet dark editorial layout with restrained crimson accents, real Windows screenshots as product evidence, uncluttered white/neutral secondary sections. Do not restyle the existing product UI merely to match the brand.
- GitHub README uses theme-aware banner with the real product screenshots below, then downloads/releases, features, usage, licensing, attribution and contributions. Social card contains no unsupported performance claim.
- Production artwork is independent, but no trademark clearance is claimed. Preserve upstream GPL and third-party notices when preparing public repository. The new private release candidate embeds the selected branding; distribution remains gated on owner approval.

### GitHub README integration
```html
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/branding/readme-banner-dark.png">
  <img src="docs/branding/readme-banner-light.png" alt="Cove — A quiet island for Windows" width="100%">
</picture>
```
Upload the separate social-preview PNG in repository social preview settings after approval.

### Web integration
```html
<link rel="icon" type="image/svg+xml" href="/branding/favicon.svg">
<link rel="alternate icon" href="/branding/favicon.ico">
<link rel="apple-touch-icon" href="/branding/apple-touch-icon.png">
<meta property="og:image" content="https://YOUR-PUBLISHED-DOMAIN/branding/og-image.png">
```
A future Cove site may use these assets; no website is currently published.

### Windows integration
Replace app resources in a **separate private branding commit** after approval. Provide a compact Appearance → App icon control with Black / White choices. Persist the choice alongside existing settings. Change the running window icon through native window icon messages and update the Cove-owned Start menu shortcut only, without changing the app theme. Do not promise that Windows Explorer or pinned shortcuts will reflect an icon change immediately: they may cache the executable/shortcut icon; document this limitation and verify actual behavior. Packaged default remains Black. The tray icon is independent. The checked-in tray SVGs and ICOs now use crimson optical marks rather than the earlier monochrome kit. Use theme-aware native tray resource IDs, driven by system taskbar theme change events rather than a new polling loop. Verify actual 100%, 125%, 150% and 200% display scaling and light/dark taskbar switching on Windows. No runtime dependency, network request, animation or extra process is required by the static assets.

### QA
All Windows app and tray ICO entries were decoded and verified at their exact nine dimensions; favicon includes four sizes. Transparent corners verified. Jaksenc icon tool audited ten SVG icon files at 16 px: zero errors; fixed brand palette warnings are intentional. Real Windows shell icon caching and taskbar switching remain unverified until integration. Space Grotesk is distributed under SIL Open Font License; license included for attribution.

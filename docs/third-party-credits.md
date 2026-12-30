# Attribution and third-party services
Cove is an independently maintained derivative of [Astraeus 2.10.0 by Icetist](https://github.com/Icetist/Astraeus/tree/8c7e6aa2ffa5bd036a3b835eaeec311054f0b518), copyright © 2026 Icetist. Cove modifications began in December 2026 and are documented in the changelogs. The original renderer, platform integration, widgets and other inherited components remain under [GNU GPL v3](../LICENSE). Preserve all original notices; Cove is not an official Astraeus release or an endorsement by the original maintainers. Original Astraeus contributors and testers are credited by the upstream project.

## Bundled resources
- [Outfit](https://github.com/Outfitio/Outfit-Fonts), [OFL 1.1 notice](../LICENSES/Outfit-OFL.txt)
- [Nunito](https://github.com/googlefonts/nunito), [OFL 1.1 notice](../LICENSES/Nunito-OFL.txt)
- [Google Material Symbols](https://github.com/google/material-design-icons), [Apache 2.0 notice](../LICENSES/MaterialSymbols-Apache-2.0.txt)
- Space Grotesk brand artwork uses the [OFL notice](branding/Space-Grotesk-OFL.txt).

The verified Cove executable is unsigned. Original Astraeus site, screenshots, site dependencies, funding and signing metadata are intentionally absent from this clean public snapshot; the private development records are retained.

- Hugging Face provider artwork: [provenance and permission](../LICENSES/Launch-AI-marks.md). User-chosen local icons are not bundled.

## Optional services
- Forecast and city data: [Open-Meteo](https://open-meteo.com/en/license), CC BY 4.0 data with attribution; Cove formats the original forecast data (including unit conversion and display summaries). Free service is noncommercial, with limits ([terms](https://open-meteo.com/en/terms)).
- Automatic location: [IP-API](https://ip-api.com/docs/legal), optional and disabled by default. The free endpoint is HTTP, noncommercial; choose a city instead to use Open-Meteo's HTTPS geocoding.
- Public IP diagnosis: [ipify](https://www.ipify.org/), only when the related functionality is requested.
- Optional lyric lookup uses [LRCLIB](https://lrclib.net/), [NetEase Cloud Music](https://music.163.com/) and [Kugou](https://www.kugou.com/). Provider availability and rights vary; Cove does not distribute a lyric catalog, bundle song recordings or grant rights to third-party lyrics.
- Connected widgets and calendars use the respective user-selected service; users must follow the provider's access terms. Tokens are supplied by the user, not included in the source or packages.
- Game cover lookup is local-only; Shelf does not automatically request remote webpage previews.

No commercial API access or provider endorsement is claimed. Optional service terms can change and must be respected separately from Cove's GPL software license.

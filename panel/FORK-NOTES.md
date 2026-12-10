# OpenOSC Panel in this fork

This folder is a copy of [Fyfar/openosc-panel](https://github.com/Fyfar/openosc-panel) 0.39.0 (MIT, see
`LICENSE`; upstream commit `8f7434a`) with the interface languages added:

- Deutsch, Español, Français, Italiano, Русский, Українська, 简体中文; English is the default and the fallback.
- Language files `src/i18n/<language>.ts`. There is no language button: served by the Wireless Module, the Panel shows the
  language set on the module's overview page (`GET /language.json`); elsewhere it uses the browser language.
- `npm run check:i18n` checks keys and placeholders.
- `scripts/bundle.mjs` allows 320,000 B for the module bundle instead of 218,000 B (the companion slot has room).

Build the Wireless Module bundle and the module images from the repository root:

    cd panel && npm ci && npm run build:bundle && cd ..
    python3 scripts/build_firmware.py --esp32-only --panel --panel-file panel/dist/bundle/openosc-panel.html.gz

`../panel-i18n/` holds the first version of these changes as patches for upstream (with a language picker in the Panel).

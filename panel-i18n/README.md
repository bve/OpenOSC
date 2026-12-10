# OpenOSC Panel: interface languages

Note: these patches are the first version, with a language picker in the Panel. The copy in `../panel/` has no picker
and takes the language from the Wireless Module (see `../panel/FORK-NOTES.md`).

Patch for [Fyfar/openosc-panel](https://github.com/Fyfar/openosc-panel) (version 0.39.0). It adds the
interface languages German, Spanish, French, Italian, Russian, Ukrainian and Simplified Chinese, with an English
fallback: a text without an entry shows English.

- Language files: `src/i18n/<language>.ts`; the English text is the key.
- A language picker next to the theme picker; the choice is kept in the browser (localStorage), and the
  browser language is the default.
- `npm run check:i18n` checks keys and placeholders.

Apply it to a clone of the panel:

    git clone https://github.com/Fyfar/openosc-panel && cd openosc-panel
    git am /path/to/000*.patch

Notes:

- The module bundle grows from about 190 KB to about 296 KB (gzip), above the 218 KB budget in
  `scripts/bundle.mjs`. The Wireless Module partition has room; the budget needs a decision before a pull
  request.
- Tested in a browser on the connect screen only, not with a connected meter.

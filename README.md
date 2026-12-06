# Shinso — Kamishini no Yari (Skyrim VR)

Source for **Shinso**, a Skyrim VR mod that brings Ichimaru Gin's Zanpakuto from BLEACH into the game: Shikai,
Bankai and Butō Renjin, driven by a native SKSE plugin.

**To play it, download it from Nexus:**
https://www.nexusmods.com/skyrimspecialedition/mods/183533

This repository holds the author's own source as released in **version 2.1**. It is not a playable package.

| Folder | Contents |
|---|---|
| `papyrus/` | Papyrus source (`.psc`) of the Shinso scripts |
| `plugin/` | `ShinsoJCE.esp` |
| `native/` | ShinsoNative, the SKSE plugin (C++), with its tests, build script and licence notices |
| `docs/` | The README, changelog, credits and PCVR notes shipped with 2.1 |

## Not included

- **Meshes, `ShinsoJCE.bsa` and compiled scripts or DLLs.** Get them from the Nexus download.
- **ap05's Judgement Cut End scripts and effect geometry.** They belong to ap05; the mod requires
  *Judgement Cut End - ap05's Remake* and its VR port (see `docs/CREDITS.txt`).
- **The third-party C++ libraries** that the 2.1 source download bundles under `native/vendor/`.
  `native/DEPENDENCIES.json` pins each one (CommonLibSSE-NG by commit, the others by version). To build, take
  `vendor/` from the `ShinsoNative-6.8-Source-GPL.zip` file on the Nexus page, then follow `native/BUILDING.md`.

## Licence

ShinsoNative is GPL-3.0 (`native/LICENSE.txt`; third-party notices in `native/THIRD-PARTY.txt` and
`native/licenses/`). The Papyrus scripts and the plugin carry no separate licence; ask before reusing them.

BLEACH, Gin Ichimaru and Kamishini no Yari belong to Tite Kubo. This is a free, non-commercial fan mod.

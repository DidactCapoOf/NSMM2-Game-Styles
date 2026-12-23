# NSMB Wii & NSMB DS styles for Super Mario Maker 2

A mod for **Super Mario Maker 2** running on **SMM2Recomp** that adds two new game styles under
**Extra Game Styles**, next to Super Mario 3D World:

- **New Super Mario Bros. Wii**
- **New Super Mario Bros. DS**

Each style uses graphics converted from *your own* copy of the original game, and over time gets its own
power-ups and mechanics (Penguin Suit, Mini Mushroom, hidden areas…).

> **Status: early work in progress (about 26%).** See the project page for what works today.
> Expect bugs and missing parts. Back up your saves.

---

## What you need

| | Where it comes from |
|---|---|
| **Super Mario Maker 2**, version **3.0.3** (game + update) | Dumped from your own Switch |
| **SMM2Recomp** v0.8.0 or newer, already working | Its own release page |
| **New Super Mario Bros. Wii** disc image, extracted (the `DATA/files` folder) | Dumped from your own disc |
| **New Super Mario Bros. DS** ROM (`.nds`) | Dumped from your own cartridge |
| Windows 10/11, 64-bit | |

This repository contains **no Nintendo files**: no graphics, sounds, models or code from any game.
The setup builds everything on your PC from the copies you own. Please don't share the generated files.

You only need the game whose style you want: NSMB Wii alone or NSMB DS alone works too.

---

## Install

### 1. Get the mod

Download the latest release `.zip` and extract it **inside your SMM2Recomp folder**, so that
`NSMB-Styles-Setup.bat` sits next to `smm2recomp.exe`.

```
SMM2Recomp-windows-x86_64/
├── smm2recomp.exe
├── NSMB-Styles-Setup.bat      <- from this mod
├── nsmb-styles/               <- from this mod
└── ...
```

### 2. Run the setup

Double-click **`NSMB-Styles-Setup.bat`**. It walks you through everything and asks before changing anything:

1. **Checks your SMM2Recomp** folder and game version.
2. **Asks where your games are:** pick the NSMB Wii `files` folder and/or the NSMB DS `.nds` file.
   It checks that they are the right games and regions.
3. **Converts the graphics** (ground for every theme, blocks, pipes, enemies, items) from your copies.
   This takes a few minutes. Optional HD upscaling for NSMB DS takes longer.
4. **Installs the mod** into SMM2Recomp's `mods` folder and turns it on.
5. **Rebuilds the game once** (only the first time, or after a mod update that needs it). Same wait as
   SMM2Recomp's first start.

When it says **Done**, start SMM2Recomp as usual.

### 3. Play

In the editor, open **Game Style**. The new styles are at the bottom, under **Extra Game Styles**.

The new styles aren't compatible with the other game styles: switching a course to or from them may change or
remove parts, as with 3D World.

---

## Update

Download the new release, extract it over the old one and run `NSMB-Styles-Setup.bat` again. It keeps your
settings and only redoes the steps that changed.

## Uninstall

Run `NSMB-Styles-Setup.bat` and choose **Uninstall**. It turns the mod off, removes its files and restores
SMM2Recomp's original game library. Your courses and saves are not touched.

---

## Troubleshooting

**The new buttons don't show up.**
Mods are only read when the game starts: close it completely and start it again. If SMM2Recomp closed with an
error last time, it turns mods off on the next start. Run the setup again, or set the mod back to `1` in
`mods/mods.ini`.

**The game closes with an error.**
Send `smm2recomp.log` and the files in `mods-code/` (`*.log`) along with what you were doing.

**The graphics look like NSMBU.**
In the editor, switch to another style and then back to NSMB Wii / NSMB DS, so the game reloads its graphics.

---

## How it works (short version)

- **Code mods** (`mods-code/*.dll`) hook into the recompiled game through a small mod host built into
  SMM2Recomp's game library. They are reloaded live, with no rebuild.
- **The style buttons** come from a modified editor layout. Picking NSMB Wii loads the NSMBU engine
  with a "Wii" flag, and the mod then makes the game open the Wii graphics (`WW_*` files) instead of NSMBU's
  (`WU_*`). NSMBU courses keep their own look.
- **Ground** is rebuilt from each original tileset, using the game's own tile definitions (top, fill, edges,
  corners) and upscaled.
- **Enemies and items** are drawn again, frame by frame, from the original 3D models and animations, in the
  format SMM2 uses for its pre-rendered sprites (colour plus normal maps).
- **Mechanics** such as the Penguin Suit slide follow the values from the NSMB Wii decompilation.

## Credits

- SMM2Recomp and its authors, for making this possible.
- The NSMB Wii decompilation project, for documenting how the original game works.
- The Wii / DS modding community, for documenting the file formats.

Fan project, not affiliated with or endorsed by Nintendo. *Super Mario Maker 2*, *New Super Mario Bros. Wii* and
*New Super Mario Bros. DS* are trademarks of Nintendo.

---

## Repository layout

| Folder | What it is |
|---|---|
| `index.html`, `img/` | The project page (GitHub Pages) |
| `src/modhost/` | The mod host compiled into SMM2Recomp's game library: live-reloaded code mods and function hooks (`modhost.c`, hook lists, and the additions to SMM2Recomp's `patches.py`) |
| `src/code-mods/` | Code mods: `estilos.c` (the style buttons and the Wii/DS file redirect), `penguin.c` (Penguin Suit slide and swim) |
| `tools/` | Converters: ground (`auto_wii.py`), Wii models and animations (`mdl0.py`), sprite renderer (`sprite_render.py`, `raster.c`), enemies (`enemy_wii.py`), Switch formats (SARC, BNTX, BFLYT) |

The tools are developer versions: their input and output paths are still set at the top of each script. The
`NSMB-Styles-Setup.bat` wizard described above will wrap them.

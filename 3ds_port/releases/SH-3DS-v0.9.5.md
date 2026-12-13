## SH-3DS v0.9.5

**One build now runs on both Old and New Nintendo 3DS systems.** New 3DS adds stereoscopic 3D and three optional camera views. The port now recognizes nine disc revisions across the US, Europe and Japan.

### What's new since v0.9.1.1

- **Old 3DS support.** The game detects your system, selects a hardware profile and keeps the original camera on Old 3DS. Start with a 30 FPS limit on older systems.
- **Stereoscopic 3D.** Use the depth slider on supported New 3DS models. Set it to zero for a single view. Prerendered movies remain 2D.
- **More camera choices.** Switch between Original, TPS, over-the-shoulder and First Person on New 3DS. Each view remembers its own controls, button assignments and run mode. Adjust C-stick sensitivity and axis inversion independently.
- **Text options.** Preview dialogue and interaction text in an Alchemilla room. Set depth, outline and frame separately for each style. Outlines start off, and you can disable cutscene subtitles.
- **Regional support.** Use USA 1.0 or 1.1, Europe 1.0, Japan 1.0, 1.1 or 1.2, or any of the three corresponding Japan FIX variants. The European disc offers five languages. Each region has its own virtual memory cards.
- **Rendering and audio.** A hybrid PICA200 renderer, updated geometry and texture caches, and changes to audio mixing and movie decoding reduce the work per frame. New 3DS loads nearby outdoor geometry earlier to reduce visible gaps and pop-in.

### Fixes and refinements

- TPS keeps its vertical angle when crossing street boundaries. First Person hides Harry's head during movement and improves the view close to walls.
- Alternate views offer more forgiving targeting and a **Reticle** setting with Aim only, Always and Off. Aim only is the default.
- Fixed a crash when opening the inventory, corrected stereo text placement and removed the stray image in the Nowhere elevator sequence.

### Install or update

1. Back up `sdmc:/3ds/silenthill/`, including your memory cards and settings.
2. Choose **one** download. Copy the `.3dsx` to the SD card's `3ds` folder for the Homebrew Launcher, or install the `.cia` for the HOME Menu. The CIA keeps the previous Title ID.
3. Put your own raw, single-track MODE2/2352 BIN and matching CUE in `sdmc:/3ds/silenthill/`. Original filenames work when there is one matching pair. Existing `sh1.bin` and `sh1.cue` files take priority.

The original game image is required and is not included. Existing US save filenames are unchanged. Press **START** for the pause menu or open **Options → 3DS Options** for additional settings.

### Testing and limitations

Testing in Azahar covered both hardware profiles, all nine disc revisions during development, camera changes, stereo rendering and selected save, inventory, cutscene and street sequences. Full playthroughs of v0.9.5 on both hardware families remain unconfirmed. Performance varies by scene, particularly in stereo. Please include your console model, disc revision, camera, 3D slider position and location when reporting issues.

### SHA-256

```text
3c40c606f9a2336e22570d64f08a60ae5db5e6cd51f7080610e2df7c10b960ce  SH-3DS-v0.9.5.3dsx
dbbcc0fadbe930c5afbd17bb1465083dcb9412e06c7ccedcd4c5b6bc523c1ce5  SH-3DS-v0.9.5.cia
```

[Full comparison with v0.9.1.1](https://github.com/platonovns/sh-3ds/compare/sh-3ds-v0.9.1.1...sh-3ds-v0.9.5)

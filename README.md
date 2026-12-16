# SH-3DS

<img width="1163" height="777" alt="image" src="https://github.com/user-attachments/assets/f78eabb4-2197-4022-a9b8-c39e0a15398f" />

https://www.youtube.com/watch?v=DMqVBZ0_AkQ

SH-3DS is a native port of the original **Silent Hill** for the Old and New Nintendo 3DS families. You need a compatible disc image from your own copy of the game.

**[Download v0.9.5.1](https://github.com/platonovns/sh-3ds/releases/tag/sh-3ds-v0.9.5.1)** · [What's changed](3ds_port/releases/SH-3DS-v0.9.5.1.md)

## Choose a build

Both downloads detect the console automatically. Pick one installation method.

**Original Nintendo 2DS** users can update to v0.9.5.1 to fix the black screen at startup. Both screens share one backlight, so the game leaves it on and hides **Lower auto**. New Nintendo 2DS XL keeps separate backlight controls.

| File | Installation |
| --- | --- |
| [SH-3DS-v0.9.5.1.3dsx](https://github.com/platonovns/sh-3ds/releases/download/sh-3ds-v0.9.5.1/SH-3DS-v0.9.5.1.3dsx) | Copy to the SD card's `3ds` folder and launch with the Homebrew Launcher. |
| [SH-3DS-v0.9.5.1.cia](https://github.com/platonovns/sh-3ds/releases/download/sh-3ds-v0.9.5.1/SH-3DS-v0.9.5.1.cia) | Install on a system with custom firmware for a HOME Menu icon. This version keeps the previous Title ID. |

**Updating from an earlier release?** Back up `sdmc:/3ds/silenthill/` first. Replace your old 3DSX or install the new CIA. Keep your disc files, settings and virtual memory cards in place. If you have used a test build, remove any diagnostic input or benchmark markers you created.

## Prepare the game files

Place one matching BIN/CUE pair in `sdmc:/3ds/silenthill/`. Use a raw single-track MODE2/2352 image. You can keep the original filenames if they share the same base name and the CUE references the correct BIN. The legacy names take priority.

```text
sdmc:/3ds/silenthill/sh1.bin
sdmc:/3ds/silenthill/sh1.cue
```

| Disc region | Recognized revisions | Virtual card 1 |
| --- | --- | --- |
| USA | 1.0, 1.1 | `memcard.mcr` |
| Europe | 1.0 | `memcard-pal-1.mcr` |
| Japan | 1.0, 1.1, 1.2 and their three FIX variants | `memcard-jpn-1.mcr` |

Each region has eight virtual cards. Revisions within a region share the same bank. US cards 2–8 retain their existing names, from `memcard2.mcr` through `memcard8.mcr`. The European disc offers English, German, French, Spanish and Italian.

## Playing on Old and New 3DS

| Feature | Old 3DS family | New 3DS family |
| --- | --- | --- |
| View | Original camera, 2D | Original, TPS, over-the-shoulder (OTS), First Person |
| Stereo | Off | Use the 3D slider on systems with a 3D display |
| Map shortcuts | START + D-pad | SELECT + D-pad |
| Gameplay frame limit | 30 or 60 FPS | 30, 60 or Unlocked |

Start with **30 FPS** on Old 3DS. Performance varies by scene and model. The frame limit does not guarantee a sustained frame rate. A previous version was completed on real New 3DS hardware with the Good+ ending. Testing of v0.9.5 covered selected scenes and routes in Azahar. Full playthroughs of this release on both hardware families remain unconfirmed.

- **START** opens the pause menu. Use the D-pad to select and change items, **B** to confirm and **A** or **START** to resume. **SELECT** opens the original map.
- Hold the map shortcut modifier and use **Up/Down** for brightness, **Left** for map visibility or **Right** for inversion.
- **Controls** offers Tank, Modern and Hybrid. Hybrid uses camera-relative movement on the Circle Pad and tank controls on the D-pad. Run modes include Classic, Always run, Toggle run and Analog run.
- On New 3DS, use the C-stick to look around. Each camera remembers its own bindings and movement preferences. **Reticle** defaults to Aim only, with Always and Off available in the alternate views.
- Open **Options → 3DS Options → Text options** to preview dialogue and interaction text in an Alchemilla room. Set the outline and frame separately for each style, adjust depth in stereo or switch cutscene subtitles off.
- The lower screen also provides map and status displays. Pause settings include the HUD, HP indicator, frame counter, audio mode, lower-screen backlight and virtual card selection.

Settings are stored in `native_settings.cfg`, `game_options.dat` and `controls.dat` in the game folder. Older profiles are migrated when loaded.

## Building from source

The 3DS build uses devkitPro's devkitARM, libctru and citro3d, plus GNU make,
Python 3, `patch`, `picasso`, `3dsxtool`, and the tools provided by devkitPro's
3DS development environment. The release build used Linux/WSL, devkitARM GCC
16.1.0, citro3d 1.7.1-2, and a libctru installation recorded as 2.7.0-1 whose
`mcuhwc.h` defines `InfoLedPattern`. A
different locally installed libctru defines `MCU_InfoLedPattern` instead and
fails to compile this release; compatibility with that version is not yet
verified. The PsyCross submodule must be initialized at the
commit pinned by this repository. No personal game image is used by the normal
source preparation scripts; the image is required to run the result.

The following is the Linux/WSL procedure. A clean-object build was verified
with the matching local toolchain and the initialized PsyCross submodule; a
fresh clone on a second machine has not yet been verified:

```sh
git submodule update --init pc_port/PsyCross
export DEVKITPRO=/path/to/the/compatible/devkitpro
export DEVKITARM="$DEVKITPRO/devkitARM"
export PATH="$DEVKITPRO/tools/bin:$DEVKITARM/bin:$PATH"
cd 3ds_port
make -j8 -f Makefile.game SH_3DS_DEPLOY=0
```

The expected output is `3ds_port/silenthill_game.3dsx`, accompanied by the
ELF, map and SMDH files. `SH_3DS_DEPLOY=0` disables an optional local
post-build hook; a clean checkout does not include that hook. Generated
provenance and symbol reports are written to `3ds_port/build/reports/`.

### CIA packaging

`3ds_port/cia/package.py` packages a built ELF using the included custom panel
CGFX, icon PNG and WAV in `3ds_port/packaging/`, plus external `bannertool`
and `makerom`; it then runs the included container verifier. From `3ds_port`:

```sh
python3 cia/package.py \
  --elf silenthill_game.elf \
  --bannertool /path/to/bannertool --makerom /path/to/makerom \
  --output build/cia
```

The script writes `SH-3DS-v0.9.5.1.cia`, `SH-3DS.smdh` and `SH-3DS.bnr` under
the output directory. No separate image or audio conversion tool is needed for
the supplied inputs: bannertool converts the PNG and WAV while packaging. The
pre-converted CGFX is retained as the known-working input; an editable source
and repeatable CGFX conversion have not been established. The presentation
inputs are included in the source tree; makerom and bannertool must be supplied
separately. A fresh clone on a second machine remains untested.

The local verification used [Project_CTR makerom](https://github.com/3DSGuy/Project_CTR)
commit `d52c2b0e788c2d085763d7c5dcc4b2edd9ffb7d8` and
[bannertool](https://github.com/diasurgical/bannertool) commit
`16d8c5a0ce02a5e06e64ab42275132fca57c04a2` (buildtools submodule
`b7043ff1854be48ef0d055bba81b0a69a5bc892f`).
For example, with Git, GNU make and a native C/C++ compiler installed, build
these external tools in a separate directory:

```sh
git clone https://github.com/3DSGuy/Project_CTR.git
git -C Project_CTR checkout d52c2b0e788c2d085763d7c5dcc4b2edd9ffb7d8
make -C Project_CTR/makerom deps program
git clone https://github.com/diasurgical/bannertool.git
git -C bannertool checkout 16d8c5a0ce02a5e06e64ab42275132fca57c04a2
git -C bannertool submodule update --init --recursive
make -C bannertool output/linux-x86_64/bannertool
```

The verified executable paths on x86-64 Linux are
`Project_CTR/makerom/bin/makerom` and
`bannertool/output/linux-x86_64/bannertool`. The latter target avoids the
optional zip step. Toolchain installation and equivalent paths on other hosts
have not been verified here.

## Credits and licensing

SH-3DS is based on the `pc-port` work in
[SlickAmogus/silent-hill-decomp](https://github.com/SlickAmogus/silent-hill-decomp)
and uses [PsyCross](https://github.com/SlickAmogus/PsyCross). The 3DS port was
developed primarily with the help of OpenAI Codex, with development direction,
hardware testing and iteration by the project author. Thanks to the upstream
decompilation, PC-port, PsyCross and third-party contributors.

See [COPYRIGHT.md](COPYRIGHT.md), [LICENSE](LICENSE), the PsyCross submodule and
the individual components' notices for applicable terms. The root GPL file
does not grant a license to Konami's original game or to the decompilation.
See [source provenance](docs/source-provenance.md) for the repository's
game-related data and upstream history.

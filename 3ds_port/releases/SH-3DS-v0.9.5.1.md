## SH-3DS v0.9.5.1

**Fix for black screens on the original Nintendo 2DS.** The two screens share a backlight. In v0.9.5, turning off the lower backlight during startup could leave both screens dark while the game kept running.

The game now leaves the shared backlight under system control and hides **Lower auto** on the original 2DS. This also covers movies, cutscenes, returning from HOME and playing with both Map and HUD disabled. No settings reset is needed.

Other 3DS models and the New Nintendo 2DS XL keep their existing controls. If the console model cannot be identified, the game leaves the backlight alone.

### Updating

Back up `sdmc:/3ds/silenthill/`, then replace your previous `.3dsx` or install the `.cia` over the existing application. The CIA keeps the same Title ID. Keep your game files, virtual memory cards and settings in place. The original game data is required and is not included.

### Verification

Host tests covered all six console models with simulated system services, including HOME, sleep and model detection failures. Testing on a physical original 2DS is still pending.

### SHA-256

```text
5c05d9290b946e0f1898aa33ef1e1d2b82baf36342566541bbcc08abb13cb53a  SH-3DS-v0.9.5.1.3dsx
100c368c10c11984f40334222ab8b5ddceb0de0e26c96164526a949f8a520f17  SH-3DS-v0.9.5.1.cia
```

[Changes since v0.9.5](https://github.com/platonovns/sh-3ds/compare/sh-3ds-v0.9.5...sh-3ds-v0.9.5.1)

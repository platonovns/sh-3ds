## SH-3DS v0.9.5.2

**Fixes the empty boss room after the Midwich school elevator.** If you got stuck there, update the game and load an in-game save from before the elevator.

On a slow frame, the game could skip the initial enemy check when entering a room. Later checks only covered enemies farther away, leaving Split Head outside the search area. The fix applies across maps and preserves the original difficulty, story and defeated-enemy checks.

The fire in the introductory scene also had a separate problem. The school script and the renderer used different copies of the effect flag. They now share the same flag.

### Updating

Back up `sdmc:/3ds/silenthill/`, then replace your previous `.3dsx` or install the `.cia` over the existing application. The CIA keeps the same Title ID. Keep your game files, virtual memory cards and settings. Original game data is required and is not included.

### Verification

An ARM regression test reproduced the missed spawn in v0.9.5.1 at four VBlanks. The updated test covers 288 automatic spawn entries across 39 map headers in isolation. The elevator transition was tested in Azahar with a copy of a US school save. Physical console confirmation is pending.

### SHA-256

```
d6d2058de579ca3d8f27534fc2ed61056a61551a1db1fc50082d316922592b95  SH-3DS-v0.9.5.2.3dsx
b43e95bb658d0984ffccd386961eeff92aa9d02ec0a37463208d6741bddd3376  SH-3DS-v0.9.5.2.cia
```

[Changes since v0.9.5.1](https://github.com/platonovns/sh-3ds/compare/sh-3ds-v0.9.5.1...sh-3ds-v0.9.5.2)

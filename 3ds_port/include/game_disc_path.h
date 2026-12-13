#ifndef SH_GAME_DISC_PATH_H
#define SH_GAME_DISC_PATH_H
#ifdef __cplusplus
extern "C" {
#endif
/* Selected once before boot, then shared by FS, XA, CD and movie cursors. */
const char *game_disc_bin(void);
const char *game_disc_cue(void);
#ifdef __cplusplus
}
#endif
#endif

#ifndef SH_TEXT_OPTIONS_H
#define SH_TEXT_OPTIONS_H
/* Depth is encoded as -3..+5 pixels per eye, biased for settings storage. */
#define TEXT_SCREEN 3u
typedef struct { unsigned depth, outline, frame; } TextOptions;
extern TextOptions game_text[2]; /* interactions, timed dialogue */
extern unsigned game_text_context, game_text_preview, game_subtitles;
void game_text_commit(void);
static inline int text_shift(unsigned depth,float slider)
{
    float dx=((int)depth-(int)TEXT_SCREEN)*slider+0.5f;
    return (int)dx-(dx<(int)dx);
}
static inline unsigned text_ink(unsigned outline)
{
    return outline==1?40:8;
}
#endif

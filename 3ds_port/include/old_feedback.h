#ifndef SH_OLD_FEEDBACK_H
#define SH_OLD_FEEDBACK_H
#include <stdint.h>
/* Only the Old room supervisor sets this flag. The access barriers remain
 * effective after the flag is turned off until both snapshots are drained. */
extern unsigned old_room_feedback;
void old_feedback_counts(unsigned *partial,unsigned *full,unsigned *fallback);
/* Per-frame elapsed ticks on the render thread, except crop_pixels.
 * wait is a subset of GP_SYNC. gx excludes flush/invalidate and the
 * one-time comparison. AB_FEEDBACK counts CPU RGB5 conversion alone. */
typedef struct { unsigned gx,wait,cache,check,crop_pixels,tex_page,tex_clut,tex_kind,tex_bounds,joined,blocked,parts,fences,avoided,empty; } OldFeedbackTiming;
int game3ds_flare_write(unsigned x);
void old_feedback_barrier(unsigned joined);
void old_feedback_drain(OldFeedbackTiming *out);
void old_feedback_flush(void);
void old_feedback_touch(unsigned x,unsigned y,unsigned w,unsigned h);
void old_feedback_window(unsigned page,unsigned kind,unsigned bounds);
void old_feedback_texture(unsigned page,unsigned clut);
void old_feedback_crop(unsigned x,unsigned y,unsigned w,unsigned h);
int old_feedback_retain(unsigned origin,uint16_t *words);
#endif

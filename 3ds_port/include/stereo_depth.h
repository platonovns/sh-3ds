#ifndef SH_STEREO_DEPTH_H
#define SH_STEREO_DEPTH_H

// Capture camera-space SZ before addPrim discards it. Never infer Z from
// OT bucket numbers (biased for effects, often identical across actors).
extern float stereo_strength;
extern int stereo_loading;
void stereo_loading_actor(unsigned focal);
// SZ=1 is inside the near clip. Reserve it for the adjustable text plane.
#define STEREO_TEXT_PLANE 1u
void stereo_record(const void *packet,unsigned a,unsigned b,unsigned c,unsigned d);
static inline void stereo_sprite(const void *packet,unsigned z)
{
    if(stereo_strength)stereo_record(packet,z,z,z,z);
}
#endif

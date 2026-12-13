#ifndef SH_STEREO_PANEL_H
#define SH_STEREO_PANEL_H
// Keep the 320-column foreground pixel-aligned. Distribute odd disparities
// between eyes without resampling the movie or the menu font.
static inline int panel_offset(float strength,int eye)
{
    int d=(int)(6.f*strength+.5f);
    return eye?-(d/2):(d+1)/2;
}
static inline int panel_back(float strength,int eye)
{
    int d=(int)(4.f*strength+.5f);
    return eye?d/2:-((d+1)/2);
}
// The glow has no horizontal texture. Add a soft luminance falloff on
// the rear plane. Extend behind the front panel to cover disocclusions.
static inline float panel_gain(float strength,float inward)
{
    return 1.f-strength*.55f*(46.f-inward)/50.f;
}
#endif

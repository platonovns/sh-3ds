#ifndef SH_3DS_OLD_ACTOR_CLIP_H
#define SH_3DS_OLD_ACTOR_CLIP_H

// A lit mesh has no GTE consumers between its face tests. Keep only the
// last three SXY indices, including the second test of a rejected quad.
// A rejected depth does not issue NCLIP and must not change these.
typedef struct {
    unsigned char a, b, c;
    unsigned char valid;
} OldActorClip;

static inline int old_actor_area(const DVECTOR *a, const DVECTOR *b, const DVECTOR *c)
{
    // Match the low word of MAC0 even for inputs outside the RTPT range.
    return (int)((unsigned)(b->vx-a->vx)*(unsigned)(c->vy-a->vy)
               - (unsigned)(c->vx-a->vx)*(unsigned)(b->vy-a->vy));
}

static inline int old_actor_front(const DVECTOR *xy, const unsigned char *v, OldActorClip *last)
{
    unsigned a=v[0], b=v[1], c=v[2];
    int area=old_actor_area(xy+a,xy+b,xy+c);
    int visible=area>0;
    if (!visible && v[3]!=255) {
        a=v[3];
        visible=old_actor_area(xy+a,xy+b,xy+c)<0;
    }
    last->a=a;
    last->b=b;
    last->c=c;
    last->valid=1;
    return visible;
}

static inline unsigned old_actor_sxy(const DVECTOR *v)
{
    unsigned word;
    __builtin_memcpy(&word,v,sizeof(word));
    return word;
}

static inline void old_actor_finish(const DVECTOR *xy, const OldActorClip *last)
{
    if (!last->valid) return;
    // One real instruction restores FLAG, MAC0 and GTE internal state.
    gte_ldsxy3(old_actor_sxy(xy+last->a),old_actor_sxy(xy+last->b),old_actor_sxy(xy+last->c));
    gte_nclip();
}

#endif

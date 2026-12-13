#ifndef OLD_BONE_MATRIX_H
#define OLD_BONE_MATRIX_H

// Vw_MultiplyAndTransformMatrix uses three RTIR operations, then
// RTIRTR. Only the nine signed rotation results survive the final
// instruction. The original translation still sets all IR, MAC, FLAG
// and private GTE state. The destination must be disjoint from inputs.
static inline void old_bone_rotation(const MATRIX *a, const MATRIX *b, MATRIX *out)
{
    for (int i = 0; i < 3; ++i)
    {
        const int x = a->m[i][0], y = a->m[i][1], z = a->m[i][2];
        for (int j = 0; j < 3; ++j)
        {
            // Each signed 16x16 product fits int, their sum needs 33 bits.
            const long long dot = (long long)(x * b->m[0][j]) +
                                  (y * b->m[1][j]) + (z * b->m[2][j]);
            const int v = (int)(dot >> 12);
            out->m[i][j] = v < -32768 ? -32768 : v > 32767 ? 32767 : v;
        }
    }
}

// Transposed RT(V0) followed by GPF12 for the light direction.
// Both intermediate vectors saturate to signed 16-bit. The point
// position uses the same rotation, without the gain.
static inline int old_bone_sat(long long x)
{
    x >>= 12;
    return x < -32768 ? -32768 : x > 32767 ? 32767 : (int)x;
}

static inline int old_bone_axis(const MATRIX *m, int i, short x, short y, short z)
{
    return old_bone_sat((long long)m->m[0][i]*x + (long long)m->m[1][i]*y +
                        (long long)m->m[2][i]*z);
}

static inline void old_bone_light(const MATRIX *m, short gain, const SVECTOR *dir,
                                  int x, int y, int z, SVECTOR *l, SVECTOR *p)
{
    l->vx=old_bone_sat(gain*old_bone_axis(m,0,dir->vx,dir->vy,dir->vz));
    l->vy=old_bone_sat(gain*old_bone_axis(m,1,dir->vx,dir->vy,dir->vz));
    l->vz=old_bone_sat(gain*old_bone_axis(m,2,dir->vx,dir->vy,dir->vz));
    p->vx=old_bone_axis(m,0,x,y,z);
    p->vy=old_bone_axis(m,1,x,y,z);
    p->vz=old_bone_axis(m,2,x,y,z);
}

#endif

/* Included by render_3ds.c after readback_surface().  The two renderer-owned
 * 512x512 arrays are also storage for TWO 512x240 snapshots. There is no
 * additional linear allocation. An ordinary capture/resize first drains
 * both snapshots. The upper and lower halves are cache-line disjoint.
 *
 * Ownership: when dst != NULL, the original point in OT order has already
 * invalidated image/CLUT keys and incremented canonical generation. Only
 * expansion to RGB5+STP is pending. A write to the page must expand first.
 * Replacing that same entire display page needs no old pixels. */
typedef struct {
    unsigned origin;
    uint16_t *dst;
} OldPendingPage;
static OldPendingPage old_page[2];
static unsigned old_partial_count,old_full_count,old_fallback_count;
static unsigned old_crop_verified,old_crop_failed;

enum { OLD_PITCH=512, OLD_ROWS=240, OLD_ACTIVE=(512-OLD_ROWS)*OLD_PITCH,
       OLD_SLOT=256*OLD_PITCH, OLD_BYTES=OLD_PITCH*OLD_ROWS*sizeof(uint32_t) };

void old_feedback_counts(unsigned *partial,unsigned *full,unsigned *fallback)
{
    *partial=old_partial_count;*full=old_full_count;*fallback=old_fallback_count;
}

static OldFeedbackTiming old_timing;
void old_feedback_barrier(unsigned joined)
{
    if(joined==2)old_timing.empty++;
    else if(joined)old_timing.joined++;
    else old_timing.blocked++;
}
void old_feedback_drain(OldFeedbackTiming *out)
{
    *out=old_timing;
#if defined(SH_3DS_GAME) && !defined(TEST_OLD_TIMERS)
    out->fences=queue_fences;out->avoided=queue_avoided;out->parts=queue_parts;
    queue_fences=queue_avoided=queue_parts=0;
#endif
    old_timing=(OldFeedbackTiming){0};
}

static inline uint64_t old_timing_begin(void)
{
#if defined(SH_PLAYTEST) && defined(SH_3DS_GAME)
    return game_prof_begin();
#else
    return 0;
#endif
}

/* The timestamps bracket consecutive, disjoint operations. These are
 * inclusive wall ticks (workers can preempt this thread), not PICA cycles. */
static inline void old_timing_mark(uint64_t *since,unsigned *bucket)
{
#if defined(SH_PLAYTEST) && defined(SH_3DS_GAME)
    if(*since) {
        uint64_t now=game_prof_clock();
        *bucket+=(unsigned)(now-*since);
        *since=now;
    }
#else
    (void)since;(void)bucket;
#endif
}

static void old_expand(unsigned slot,unsigned x,unsigned y,unsigned w,unsigned h)
{
    OldPendingPage *p=&old_page[slot];
    /* The source begins at original tile row 272. Adjust r.y, not the
     * logical crop origin. This preserves sampling across page edges. */
    PsxResolveRegion r={0,512-OLD_ROWS,400,OLD_ROWS,320,224,x,y,w,h};
#if defined(SH_PLAYTEST) && defined(SH_3DS_GAME)
    uint64_t start=game_prof_begin();
#endif
    psx_resolve_region(renderer.readback_color+slot*OLD_SLOT,
        renderer.readback_mask+slot*OLD_SLOT,OLD_PITCH,&r,p->dst+1024*y+x,1024);
#if defined(SH_PLAYTEST) && defined(SH_3DS_GAME)
    ab_add(AB_FEEDBACK,start);
    if(start && (w!=320 || h!=224))old_timing.crop_pixels+=w*h;
#endif
    if(w==320 && h==224) {
        ++old_full_count;
        p->dst=NULL;
    }
}

void old_feedback_flush(void)
{
    for(unsigned i=0;i<2;++i)if(old_page[i].dst)old_expand(i,0,0,320,224);
}

/* Crop only for the flare source. A source rectangle can straddle two
 * page boundaries or contain non-display words: leave those words alone.
 * The caller still uses the original memmove, including overlap semantics. */
void old_feedback_crop(unsigned x,unsigned y,unsigned w,unsigned h)
{
    if(x>=320 || y>=512 || !h || !w)return;
    for(unsigned i=0;i<2;++i) {
        const unsigned top=old_page[i].origin;
        if(!old_page[i].dst || y+h<=top || y>=top+224)continue;
        const unsigned a=y<top?top:y,b=y+h>top+224?top+224:y+h;
        old_expand(i,x,a-top,w>320-x?320-x:w,b-a);
    }
}

/* All other reads and writes take the whole intersecting version. */
void old_feedback_touch(unsigned x,unsigned y,unsigned w,unsigned h)
{
    if(x>=320 || y>=512 || !h || !w)return;
    for(unsigned i=0;i<2;++i)
        if(old_page[i].dst && y+h>old_page[i].origin && y<old_page[i].origin+224)
            old_expand(i,0,0,320,224);
}

void old_feedback_window(unsigned page,unsigned kind,unsigned bounds)
{
    old_timing.tex_page=page;old_timing.tex_clut=0;old_timing.tex_kind=kind;old_timing.tex_bounds=bounds;
}
void old_feedback_texture(unsigned page,unsigned clut)
{
    if(!old_page[0].dst && !old_page[1].dst)return;
    unsigned prev=old_full_count;
    unsigned mode=(page>>7)&3,x=(page&15)*64,y=(page&16)*16;
    if(mode>2){old_feedback_flush();return;}
    /* Every display begins at x=0. A wrapped image or CLUT always overlaps
     * that column. The Y range of a texture page never wraps. */
    if(x<320 || x+(64u<<mode)>1024)old_feedback_touch(0,y,320,256);
    if(mode<2) {
        x=(clut&63)*16;
        if(x<320 || x+(mode?256:16)>1024)
            old_feedback_touch(0,(clut>>6)&511,320,1);
    }
    if(prev!=old_full_count) {
        old_timing.tex_kind=4;old_timing.tex_page=page;old_timing.tex_clut=clut;
    }
}

static int old_copy_rows(unsigned slot)
{
    uint32_t *color=renderer.readback_color+slot*OLD_SLOT;
    uint32_t *mask=renderer.readback_mask+slot*OLD_SLOT;
    uint32_t *source=renderer.native_color.data;
    uint32_t *depth=renderer.native_target->frameBuf.depthBuf;
    const unsigned dim=GX_BUFFER_DIM(OLD_PITCH,OLD_ROWS);
    renderer.readback_valid=false;
    uint64_t t=old_timing_begin();
    int failed=R_FAILED(GSPGPU_FlushDataCache(color,OLD_BYTES)) ||
               R_FAILED(GSPGPU_FlushDataCache(mask,OLD_BYTES));
    old_timing_mark(&t,&old_timing.cache);
    if(failed)return 0;
    C3D_SyncDisplayTransfer(source+OLD_ACTIVE,dim,color,dim,
        GX_TRANSFER_FLIP_VERT(0)|GX_TRANSFER_OUT_TILED(0)|GX_TRANSFER_RAW_COPY(0)|
        GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8)|GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8)|
        GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
    old_timing_mark(&t,&old_timing.gx);
    failed=R_FAILED(GSPGPU_InvalidateDataCache(color,OLD_BYTES));
    old_timing_mark(&t,&old_timing.cache);
    if(failed)return 0;
    C3D_SyncTextureCopy(depth+OLD_ACTIVE,0,mask,0,OLD_BYTES,8);
    old_timing_mark(&t,&old_timing.gx);
    failed=R_FAILED(GSPGPU_InvalidateDataCache(mask,OLD_BYTES));
    old_timing_mark(&t,&old_timing.cache);
    if(failed)return 0;
    renderer.stats.readback_copies++;
    return 1;
}

int old_feedback_retain(unsigned origin,uint16_t *words)
{
    if(old_crop_failed || (origin!=32 && origin!=256) || !words ||
       renderer.in_frame || vram_selected || !renderer.native_target ||
       renderer.native_width!=400 || renderer.native_height!=OLD_ROWS ||
       renderer.native_color.width!=OLD_PITCH ||
       renderer.native_color.size!=OLD_PITCH*512*sizeof(uint32_t)) {
        ++old_fallback_count;
        return 0;
    }
    /* wait_idle already records GP_SYNC: expose only the inner fence's
     * exact share via its idle_ticks, never call ab_interval twice. */
#if defined(SH_PLAYTEST) && defined(SH_3DS_GAME)
    uint64_t before=renderer.stats.idle_ticks;
#endif
    wait_idle();
#if defined(SH_PLAYTEST) && defined(SH_3DS_GAME)
    if(game_prof_enabled)old_timing.wait+=(unsigned)(renderer.stats.idle_ticks-before);
#endif
    if(!old_crop_verified || !renderer.readback_color || !renderer.readback_mask ||
       renderer.stats.readback_bytes!=2*renderer.native_color.size) {
        /* The first capture doubles as an allocation and an on-device
         * comparison. The full reference's last 240 rows are disjoint
         * from test slot 0. No extra readback storage is needed. */
        uint64_t t=old_timing_begin();
        int match=readback_surface();
        old_timing_mark(&t,&old_timing.check);
        if(match)match=old_copy_rows(0);
        if(match) {
            t=old_timing_begin();
            match=!memcmp(renderer.readback_color,renderer.readback_color+OLD_ACTIVE,OLD_BYTES) &&
                  !memcmp(renderer.readback_mask,renderer.readback_mask+OLD_ACTIVE,OLD_BYTES);
            old_timing_mark(&t,&old_timing.check);
        }
        if(!match) {
            old_crop_failed=1;
            ++old_fallback_count;
            return 0;
        }
        old_crop_verified=1;
        old_page[0]=(OldPendingPage){origin,words+origin*1024};
    } else {
        /* Recycle a slot only when the same entire page will be replaced.
         * Failure falls through immediately to the legacy whole-page resolve.
         * The opposite page must survive even a failed transfer. */
        unsigned slot=old_page[0].dst && old_page[0].origin!=origin?1:0;
        if(old_page[1].dst && old_page[1].origin==origin)slot=1;
        old_page[slot].dst=NULL;
        if(!old_copy_rows(slot)) {
            old_crop_failed=1;
            ++old_fallback_count;
            return 0;
        }
        old_page[slot]=(OldPendingPage){origin,words+origin*1024};
    }
    ++old_partial_count;
    return 1;
}

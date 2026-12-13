// A and B share the same executable, hardware profile, pacing and audio.
// Switch only after a completed LCD presentation. Ignore the first 12 frames
// of every window (including the interval in which the user pressed L+R).
enum { AB_ROUTE=6, ROUTE_RING=720, AB_WINDOW=72, AB_WARM=12, AB_TOTAL=4*AB_WINDOW };
typedef struct {
    unsigned octet_frames,group_frames,sys[8],quarter,eighth,changing,spu_mode,mix_profile;
    unsigned bone[3];
    int hp;
    RoomStats room;
    OldFeedbackTiming fb;
    unsigned room_blocks;
    unsigned deferred,expanded,fallback,lite_blocks,lite_voices,flags;
    OldFrame frame;
    OldResolveStats rb;
    unsigned gp[GP_COUNT],extra[AB_TIMERS+2],scene[4];
    unsigned main_lock,begin_us,queue_us,queues,blocks,starves,drops;
    unsigned mode,cap,player,pad,uploads,misses;
    int x,z,yaw;
    unsigned width,inputs,faces,paused,direct,silent,spans,flat,native_pixels,page_pixels;
    int32_t view[7];
} AbRow;
extern unsigned old_spu_group_frames(void),old_spu_octet_frames(void);
extern unsigned old_spu_eighth_voices(void),old_spu_changing_voices(void);
extern unsigned old_spu_quarter_voices(void);
extern unsigned old_spu_room_blocks(void);
extern void old_spu_lite_counts(unsigned *,unsigned *);
extern void old_spu_mixer(unsigned mode);
extern void old_spu_span_counts(unsigned *spans,unsigned *flat);
extern void old_spu_counts(unsigned *direct,unsigned *silent);
static AbRow *ab;
static unsigned route_head,route_total;
static unsigned ab_n,ab_status,ab_notice,ab_geo,ab_light;
static unsigned ab_begin_us,ab_queue_us,ab_queues;
static uint32_t ab_audio_start[LT_AUDIO_WORDS];
extern unsigned ab_audio_wait(void);
extern void Game3ds_CpuRecorderView(int32_t out[7]);
extern unsigned game3ds_classic_view;
extern void Game3ds_ClassicView(unsigned);
extern void ab_audio_suspend(unsigned);
unsigned ab_inputs,ab_faces;
static unsigned ab_trial,ab_mode,ab_original_view,ab_window=AB_WINDOW;
static unsigned ab_warm=AB_WARM;
static void ab_switch(unsigned index)
{
    if(ab_trial==5) {
        static const unsigned modes[]={0,1,3,2,2,3,1,0};
        ab_mode=modes[index];
        game_audio_share(ab_mode>>1);
        old_spu_mixer(8+(ab_mode&1));
        return;
    }
    if(ab_trial==4) {
        // Full 2^3 comparison. The reversed second pass cancels linear drift.
        static const unsigned modes[]={0,1,3,2,6,4,5,7,7,5,4,6,2,3,1,0};
        ab_mode=modes[index];
        game_audio_share(0);
        room_set(ab_mode);
        if(ab_mode&4)old_spu_mixer(4);
        return;
    }
    if(ab_trial==3) {
        old_fast_resolve=0; // isolate only the scaled capture
        old_scaled=old_check=ab_mode=index==1 || index==2;
        return;
    }
    if(ab_trial==2) {
        ab_mode=index==1 || index==2;
        old_spu_mixer(1+ab_mode);
        return;
    }
    // Gray-code order, mirrored to limit drift. Bit 0 = classic, bit 1 = audio work off.
    static const unsigned order[]={0,1,3,2,2,3,1,0};
    unsigned mode=order[index];
    if((mode^ab_mode)&2)ab_audio_suspend((mode>>1)&1);
    Game3ds_ClassicView(mode&1);
    ab_mode=mode;
}
static void ab_start(unsigned trial)
{
    if(ab)return;
    ab=calloc(trial==AB_ROUTE?ROUTE_RING:AB_TOTAL,sizeof(*ab));
    if(!ab){ab_status=2;ab_notice=120;return;}
    ab_n=ab_status=ab_notice=0;
    old_rb=(OldResolveStats){.failed=old_rb.failed};
    ab_geo=old_geometry;ab_light=old_light;
    ab_trial=trial;
    ab_mode=ab_inputs=ab_faces=0;
    ab_window=trial==4?18:(trial==1 || trial==5)?36:AB_WINDOW;
    ab_warm=trial==4?6:AB_WARM;
    if(trial>=4)room_stats=(RoomStats){0};
    ab_original_view=game3ds_classic_view;
    if(trial==AB_ROUTE) {
        route_head=route_total=0;ab_window=60;ab_warm=0;
    } else {
        if(trial)ab_switch(0);
        old_geometry=old_light=trial?1:0;
    }
    stage11a_lifetime_audio(ab_audio_start);
    game_prof_lifetime_toggle(1);
}
// Compare equal 48-frame samples from mirrored windows. Unknown or
// unstable measurements leave the previous working sound path intact.
static unsigned ab_audio_choice(void)
{
    uint64_t sum[4]={0};
    unsigned samples[4][48],n[4]={0},offloads[4]={0},invalid=0;
    for(unsigned i=0;i<AB_TOTAL;i++) {
        const AbRow *r=ab+i;
        unsigned m=r->mode;
        if(m>3 || r->flags!=7 || r->frame.state!=11 || r->scene[0]!=24 || r->scene[1]!=4 ||
           r->scene[2] || r->player==13 || r->paused || r->pad || r->x!=ab->x || r->z!=ab->z ||
           r->yaw!=ab->yaw || r->view[0]!=ab->view[0] || r->cap!=ab->cap)return 0;
        if(i && (r->starves!=ab[i-1].starves || r->drops!=ab[i-1].drops))invalid|=1u<<m;
        if(i%36<12)continue;
        if(!r->frame.ticks || n[m]>=48)return 0;
        unsigned j=n[m]++;
        sum[m]+=r->frame.ticks;
        while(j && samples[m][j-1]>r->frame.ticks){samples[m][j]=samples[m][j-1];--j;}
        samples[m][j]=r->frame.ticks;
        offloads[m]+=r->sys[0]-ab[i-1].sys[0];
    }
    for(unsigned m=0;m<4;m++)if(n[m]!=48)return 0;
    unsigned best=0;
    for(unsigned m=1;m<4;m++) {
        if((invalid>>m)&1)continue;
        if(m>=2 && (offloads[m]<8 || ab[AB_TOTAL-1].sys[3]))continue;
        if(sum[m]*100<=sum[0]*97 && sum[m]<sum[best] &&
           (uint64_t)samples[m][45]*100<=(uint64_t)samples[0][45]*105)best=m;
    }
    return best;
}
static int ab_write(void)
{
    char path[128],tmp[128];
    unsigned long long id=svcGetSystemTick();
    snprintf(path,sizeof(path),"sdmc:/3ds/silenthill/AB_%016llX.txt",id);
    snprintf(tmp,sizeof(tmp),"sdmc:/3ds/silenthill/AB_%016llX.tmp",id);
    FILE *f=fopen(tmp,"wb");
    if(!f)return 0;
    static char buffer[8192];
    setvbuf(f,buffer,_IOFBF,sizeof(buffer));
    extern int game_spu_affinity(void),game_xa_affinity(void);
    fprintf(f,"schema=OLD_AB_1\nbuild=%s\nmodel_rc=%08x\nnew=%u\ntick_hz=%u\nclock_mhz_measured=unavailable\n"
              "clock_nominal_old_mhz=268\nframes=%u\nwindow=%u\nwarm=%u\nheap_budget=%u\n"
              "audio_started=%u\nspu_core_requested=%d\nxa_core_requested=%d\nspu_core_affinity=%d\nxa_core_affinity=%d\n"
              "audio_rendered_start=%u\nstarves_start=%u\ndrops_start=%u\n"
              "timers=inclusive_elapsed_ticks_workers_overlap\n",
            SH_BUILD_ID,(unsigned)model_result,(unsigned)game3ds_is_new,(unsigned)SYSCLOCK_ARM11,
            ab_n,ab_window,ab_warm,(unsigned)__ctru_heap_size,(unsigned)ab_audio_start[5],
            game3ds_is_new?2:-2,game3ds_is_new?3:-2,game_spu_affinity(),game_xa_affinity(),(unsigned)ab_audio_start[0],(unsigned)ab_audio_start[1],(unsigned)ab_audio_start[2]);
    fprintf(f,"trial=%s\n",ab_trial==AB_ROUTE?"route":ab_trial==5?"room_syscore":ab_trial==4?"room_native":ab_trial==3?"wide_resolve":ab_trial==2?"spu_span":ab_trial?"width_audio":"geometry");
    if(ab_trial==4)
        fprintf(f,"room_depth=%u\nroom_lite_mixer=4\nroom_mask_bits=1_ipd_2_feedback_4_mixer\n",room_depth);
    if(ab_trial==AB_ROUTE)fprintf(f,"route_total=%u\n",route_total);
    if(game3ds_is_new)fprintf(f,"audio_variants=0,2,9\n");
    else if(ab_trial==5 || ab_trial==AB_ROUTE)fprintf(f,"audio_variants=8,9\n");
    if(ab_trial==5)fprintf(f,"session_audio_choice=%u\n",room_audio_choice);
#if defined(SH_3DS_FMV)
    extern void game_fmv_route_report(FILE *);
    game_fmv_route_report(f);
#endif
    game_audio_share_report(f);
    game_cpu_audit_report(f);
    stage4_fs_game_report(f);
    fputs("csv_begin\nframe,window,keep,mode,cap,state,map,room,cutscene,enemies,player,x,z,yaw,pad,"
          "ticks,sim,raw,wait,texture,commands,lower,primitives,draws,linear,heap,file,reads,cmdpermille,vertices,lights,"
          "update,ot,decode,flush,submit,resource,io,idle,map_tick,npc,player_tick,world,present,pause,"
          "spu_lock,spu,xa_pcm,xa_worker,projection,light,mesh,resolve,covered,overflow,main_lock,"
          "begin_us,queue_us,queues,rendered,starves,drops,uploads,misses,width,inputs,faces,paused,flash,cx,cy,cz,rx,ry,rz,mix_direct,mix_silent,mix_spans,mix_flat,native_pixels,page_pixels,src_w,src_h,dst_w,dst_h,rb_calls,rb_pixels,rb_fast,rb_checked,rb_failed,"
          "requested_active,models,hits,accepted,native_vertices,native_faces,queued,submitted,batches,special,material,indices,capacity,env,builds,planes,packets,"
          "cache_ticks,issue_ticks,deferred,expanded,fallback,lite_blocks,lite_voices,room_blocks,fb_gx,fb_wait,fb_cache,fb_check,crop_pixels,remote,expired,slow,disabled,cap_alloc,cap_empty,cap_frame,cap_models,cap_faces,evicted,recycled,quarter,spu_mode,remote_frames,full_blocks,stretch,contention,tex_page,tex_clut,tex_kind,tex_bounds,eighth,changing,joined,blocked,parts,fences,avoided,empty,group_frames,hp,octet_frames,hero_draw,npc_draw,npc_logic,bone_batches,bone_vertices,bone_normals,view_hits,view_faces,mix_profile\n",f);
    for(unsigned i=0;i<ab_n;i++) {
        const AbRow *a=&ab[ab_trial==AB_ROUTE?(route_head+i)%ROUTE_RING:i];
        const OldFrame *r=&a->frame;
        fprintf(f,"%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d,%d,%u",
                i,i/ab_window,i%ab_window>=ab_warm,a->mode,a->cap,r->state,
                a->scene[0],a->scene[1],a->scene[2],a->scene[3],a->player,a->x,a->z,a->yaw,a->pad);
        const unsigned values[]={r->ticks,r->sim,r->raw,r->wait,r->texture,r->commands,r->lower,
            r->primitives,r->draws,r->linear,r->heap,r->file,r->reads,r->cmdpermille,r->vertices,r->lights,
            a->gp[GP_UPDATE],a->gp[GP_PRIMITIVE],a->gp[GP_DECODE],a->gp[GP_UPLOAD],a->gp[GP_SUBMIT],
            a->gp[GP_RESOURCE],a->gp[GP_IO],a->gp[GP_SYNC],a->gp[GP_MAP],a->gp[GP_NPC],
            a->gp[GP_PLAYER],a->gp[GP_WORLD],a->gp[GP_PRESENT],a->gp[GP_PAUSE],a->gp[GP_AUDIO_LOCK],
            a->gp[GP_SPU],a->gp[GP_XA_PCM],a->gp[GP_XA_WORKER],a->extra[AB_XFORM],a->extra[AB_LIGHT],
            a->extra[AB_MESH],a->extra[AB_FEEDBACK],a->extra[AB_TIMERS],a->extra[AB_TIMERS+1],
            a->main_lock,a->begin_us,a->queue_us,a->queues,a->blocks,a->starves,a->drops,a->uploads,a->misses,a->width,a->inputs,a->faces,a->paused};
        for(unsigned j=0;j<sizeof(values)/sizeof(*values);j++)fprintf(f,",%u",values[j]);
        for(unsigned j=0;j<7;j++)fprintf(f,",%ld",(long)a->view[j]);
        fprintf(f,",%u,%u,%u,%u,%u,%u",a->direct,a->silent,a->spans,a->flat,a->native_pixels,a->page_pixels);
        const OldResolveStats *rb=&a->rb;
        fprintf(f,",%u,%u,%u,%u,%u,%u,%u,%u,%u",rb->src_w,rb->src_h,rb->dst_w,rb->dst_h,
                rb->calls,rb->pixels,rb->fast,rb->checked,rb->failed);
        const RoomStats *s=&a->room;
        const unsigned room_values[]={a->flags,s->models,s->hits,s->accepted,s->vertices,s->faces,s->queued,
            s->submitted,s->batches,s->special,s->material,s->indices,s->capacity,s->env,s->builds,s->planes,
            s->packets,s->build_ticks,s->issue_ticks,a->deferred,a->expanded,a->fallback,a->lite_blocks,a->lite_voices,
            a->room_blocks,a->fb.gx,a->fb.wait,a->fb.cache,a->fb.check,a->fb.crop_pixels,a->sys[0],a->sys[1],a->sys[2],a->sys[3],s->cap_alloc,s->cap_empty,s->cap_frame,s->cap_models,s->cap_faces,s->evicted,s->recycled,a->quarter,a->spu_mode,a->sys[4],a->sys[5],a->sys[6],a->sys[7],a->fb.tex_page,a->fb.tex_clut,a->fb.tex_kind,a->fb.tex_bounds,a->eighth,a->changing,a->fb.joined,a->fb.blocked,a->fb.parts,a->fb.fences,a->fb.avoided,a->fb.empty,a->group_frames};
        for(unsigned j=0;j<sizeof(room_values)/sizeof(*room_values);j++)fprintf(f,",%u",room_values[j]);
        fprintf(f,",%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",a->hp,a->octet_frames,
                a->extra[AB_HERO_DRAW],a->extra[AB_NPC_DRAW],a->extra[AB_AI],
                a->bone[0],a->bone[1],a->bone[2],s->view_hits,s->view_faces,a->mix_profile);
    }
    fprintf(f,"csv_end\ncomplete=%u\n",ab_trial==AB_ROUTE?ab_n>0:ab_n==AB_TOTAL);
    int ok=!ferror(f);
    if(fclose(f))ok=0;
    return ok && rename(tmp,path)==0;
}
static void ab_finish_run(void)
{
    if(!ab)return;
    game_prof_lifetime_toggle(0);
    if(ab_trial==5 && ab_n==AB_TOTAL)room_audio_choice=ab_audio_choice();
    if(ab_trial==AB_ROUTE) {
        ab_status=!ab_n || ab_write()?1:2;
        ab_notice=120;free(ab);ab=NULL;
        return;
    }
    if(ab_trial>=4) {
        room_set(room_scope_flags());
        old_spu_mixer((room_flags&4)?8+(room_audio_choice&1):2);
        game_audio_share((room_flags&4)?(room_audio_choice>>1):0);
    }
    else if(ab_trial==3)old_scaled=old_fast_resolve=!game3ds_is_new;
    else if(ab_trial==2)old_spu_mixer(game3ds_is_new?0:(room_flags&4)?8+(room_audio_choice&1):2);
    else if(ab_trial) {
        if(ab_mode&2)ab_audio_suspend(0);
        Game3ds_ClassicView(ab_original_view);
    }
    old_geometry=ab_geo;old_light=ab_light;
    ab_status=ab_write() && ab_n==AB_TOTAL?1:2;
    ab_notice=120;
    free(ab);ab=NULL;
}
static void ab_collect(const OldFrame *frame)
{
    AbRow *a=&ab[ab_trial==AB_ROUTE?(route_head+ab_n)%ROUTE_RING:ab_n];
    if(ab_trial==AB_ROUTE && ab_n==ROUTE_RING)memset(a,0,sizeof(*a));
    a->group_frames=old_spu_group_frames();
    a->octet_frames=old_spu_octet_frames();
    a->eighth=old_spu_eighth_voices();a->changing=old_spu_changing_voices();
    a->quarter=old_spu_quarter_voices();a->hp=player_health;a->spu_mode=spu_test_mode;a->mix_profile=game3ds_is_new?mix_profile:2;
    a->frame=*frame;
    game_audio_share_stats(a->sys);
    a->room=room_stats;
    room_stats=(RoomStats){0};
    a->flags=room_flags;
    old_feedback_counts(&a->deferred,&a->expanded,&a->fallback);
    old_spu_lite_counts(&a->lite_blocks,&a->lite_voices);
    old_feedback_drain(&a->fb);
    a->room_blocks=old_spu_room_blocks();
    a->rb=old_rb;
    old_rb=(OldResolveStats){.failed=old_rb.failed};
    a->mode=ab_trial==AB_ROUTE?room_audio_choice:ab_trial?ab_mode:(unsigned)(old_geometry+2*old_light);
    uint32_t w,h;
    game3ds_gpu_extent(&w,&h);
    a->width=w;
    a->inputs=ab_inputs;a->faces=ab_faces;
    ab_inputs=ab_faces=0;
    if(game_state==11)Game3ds_CpuRecorderView(a->view);
    a->cap=fps_limit;a->player=player_state;a->pad=pad_held;
    a->x=player_x;a->z=player_z;a->yaw=player_yaw;
    a->misses=cache.misses;a->uploads=cache.uploads;
    a->main_lock=ab_audio_wait();
    a->begin_us=ab_begin_us;a->queue_us=ab_queue_us;a->queues=ab_queues;
    ab_begin_us=ab_queue_us=ab_queues=0;
    uint32_t audio[LT_AUDIO_WORDS]={0};
    stage11a_lifetime_audio(audio);
    old_spu_counts(&a->direct,&a->silent);
    old_spu_span_counts(&a->spans,&a->flat);
    a->native_pixels=old_native_pixels;a->page_pixels=old_page_pixels;
    a->paused=audio[3];
    a->blocks=audio[0];a->starves=audio[1];a->drops=audio[2];
    extern unsigned old_bone_counts[3];
    memcpy(a->bone,old_bone_counts,sizeof(a->bone));
    memset(old_bone_counts,0,sizeof(a->bone));
    ab_drain(a->gp,a->extra,a->scene);
    if(ab_trial==AB_ROUTE) {
        ++route_total;
        if(ab_n==ROUTE_RING)route_head=(route_head+1)%ROUTE_RING;
        else ++ab_n;
        return;
    }
    ++ab_n;
    if(ab_n==AB_TOTAL)ab_finish_run();
    else if(ab_trial) {
        if(game_state!=11 || a->scene[2] || (ab_trial>=4 && !room_active))ab_finish_run();
        else if(ab_n%ab_window==0)ab_switch(ab_n/ab_window);
    }
    else old_geometry=old_light=(ab_n>=AB_WINDOW && ab_n<3*AB_WINDOW);
}
void ab_gpu_sample(float begin,float queue,bool valid)
{
    if(!ab)return;
    ab_begin_us+=(unsigned)(begin*1000);
    if(valid && queue>=0){ab_queue_us+=(unsigned)(queue*1000);++ab_queues;}
}

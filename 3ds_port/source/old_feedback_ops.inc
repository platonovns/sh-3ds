/* Only the two exact SDK access patterns emitted by water.c may establish
 * a deferred page. Keep DrawSync, the DR_MOVE position in the OT, page
 * invalidation, destination overlap and the original white-pixel test. */
static void old_capture_seed(void)
{
    if(!frame_valid || frame_captured)return;
    game3ds_gpu_sync();
    if(last_frame.x==0 && last_frame.w==320 && last_frame.h==224 &&
       !last_plan.display && last_plan.width==400 && last_plan.height==240 &&
       old_feedback_retain((unsigned)last_frame.y,game3ds_canonical->words)) {
        ++game3ds_canonical->generation;
        frame_captured=1;
        old_page_publish=1;
        game3ds_gpu_dirty_rect(last_frame.x,last_frame.y,last_frame.w,last_frame.h);
        old_page_publish=0;
        return;
    }
    capture_frame();
}

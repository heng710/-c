#include "lv_video.h"

/* LVGL 8.2 官方路径，组件已移到 src/extra/libs/ffmpeg 下 */
#include "lvgl/src/extra/libs/ffmpeg/lv_ffmpeg.h"

/* 播放器句柄，只在本文件内可见 */
static lv_obj_t * g_video_player = NULL;


void lv_video_player_start(lv_obj_t *parent, const char *path, int32_t w, int32_t h, bool loop)
{
    /* 已有播放器先销毁，避免多个播放器叠加 */
    if(g_video_player != NULL)
    {
        lv_ffmpeg_player_set_cmd(g_video_player, LV_FFMPEG_PLAYER_CMD_STOP);
        lv_obj_del(g_video_player);          /* LVGL8.2 用 lv_obj_del，不是 lv_obj_delete */
        g_video_player = NULL;
    }

    /* 创建播放器控件 */
    g_video_player = lv_ffmpeg_player_create(parent);
    if(g_video_player == NULL)
    {
        return;
    }

    /* 设置视频源（绝对路径最稳） */
    lv_ffmpeg_player_set_src(g_video_player, path);

    /* 是否循环播放 */
    lv_ffmpeg_player_set_auto_restart(g_video_player, loop);

    /* 尺寸 + 居中（不需要居中可删掉 lv_obj_align 那行） */
    lv_obj_set_size(g_video_player, w, h);
    lv_obj_align(g_video_player, LV_ALIGN_CENTER, 0, 0);

    /* 开始播放 */
    lv_ffmpeg_player_set_cmd(g_video_player, LV_FFMPEG_PLAYER_CMD_START);
}


void lv_video_player_pause(void)
{
    if(g_video_player != NULL)
    {
        lv_ffmpeg_player_set_cmd(g_video_player, LV_FFMPEG_PLAYER_CMD_PAUSE);
    }
}


void lv_video_player_resume(void)
{
    if(g_video_player != NULL)
    {
        lv_ffmpeg_player_set_cmd(g_video_player, LV_FFMPEG_PLAYER_CMD_RESUME);
    }
}


void lv_video_player_stop(void)
{
    if(g_video_player != NULL)
    {
        lv_ffmpeg_player_set_cmd(g_video_player, LV_FFMPEG_PLAYER_CMD_STOP);
        lv_obj_del(g_video_player);          /* LVGL8.2 删除对象 */
        g_video_player = NULL;
    }
}

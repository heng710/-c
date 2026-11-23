#ifndef __LV_VIDEO_H
#define __LV_VIDEO_H

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"

/**
 * @brief  创建并播放视频
 * @param  parent  父lvgl对象，例：当前页面容器 或 lv_scr_act()
 * @param  path    视频绝对路径，例："/home/test.mp4"
 * @param  w       播放器宽度
 * @param  h       播放器高度
 * @param  loop    true循环播放，false播放一次
 */
void lv_video_player_start(lv_obj_t *parent, const char *path, int32_t w, int32_t h, bool loop);

/* 暂停播放 */
void lv_video_player_pause(void);

/* 继续播放 */
void lv_video_player_resume(void);

/* 停止播放并销毁播放器 */
void lv_video_player_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* __LV_VIDEO_H */

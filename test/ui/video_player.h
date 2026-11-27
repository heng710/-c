#ifndef __VIDEO_PLAYER_H
#define __VIDEO_PLAYER_H

#include <stdbool.h>
#include "lvgl/lvgl.h"

/*
 * mplayer 视频播放封装（slave 模式 + FIFO 控制）
 *
 * 板子目录约定：
 *      /my/demo          可执行程序
 *      /my/video/*.mp4   3 个视频（文件名是拼音，映射在 video_player.c）
 *
 * 用法：
 *     main.c 里  ui_init() 之后调用  video_player_init();
 *     ui_video_screen_init() 末尾调用 video_player_attach_ui();
 */

/**
 * @brief 启动视频用的 mplayer 进程（-vo fbdev2，直接画到 /dev/fb0）、建定时器
 * @return 0 成功，-1 失败
 */
int video_player_init(void);

/**
 * @brief 退出程序时调用
 */
void video_player_deinit(void);

/**
 * @brief 绑定 ui_video 页面的控件事件（必须在 ui_video_screen_init 末尾调用）
 */
void video_player_attach_ui(void);

/**
 * @brief 播放当前视频（没加载过就先 loadfile）
 */
void video_player_play(void);

/**
 * @brief 暂停（画面停在当前帧，进度保留）
 */
void video_player_pause(void);

/**
 * @brief 停止（进度归零），切视频时内部用
 */
void video_player_stop(void);

/**
 * @brief 相对跳转，单位秒。传 -10 = 倒退 10 秒，+10 = 前进 10 秒
 */
void video_player_seek_rel(int sec);

/**
 * @brief 按百分比跳转（进度条用），pct = 0~100
 */
void video_player_seek_percent(int pct);

/**
 * @brief 选中第 idx 个视频（0~2），会停止当前并直接播新的
 */
void video_player_select(int idx);

/**
 * @brief 正在播放？ true / false
 */
bool video_player_is_playing(void);

/**
 * @brief 当前视频下标（0~2）
 */
int video_player_get_index(void);

#endif

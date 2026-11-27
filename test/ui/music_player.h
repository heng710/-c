#ifndef __MUSIC_PLAYER_H
#define __MUSIC_PLAYER_H

#include <stdbool.h>
#include "lvgl/lvgl.h"

/*
 * mplayer 音乐播放封装（slave 模式 + FIFO 控制）
 *
 * 板子目录约定：
 *      /my/demo          可执行程序
 *      /my/music/*.mp3   5 首歌曲（文件名是拼音，映射在 music_player.c）
 *
 * 用法：
 *     main.c 里  ui_init() 之后调用  music_player_init();
 *     ui_music_screen_init() 末尾调用 music_player_attach_ui();
 */

/**
 * @brief 启动 mplayer 后台进程、扫描歌曲、创建进度条刷新定时器
 * @return 0 成功，-1 失败
 */
int music_player_init(void);

/**
 * @brief 退出程序时调用：关闭 mplayer、销毁定时器
 */
void music_player_deinit(void);

/**
 * @brief 绑定 ui_music 页面控件（必须在 ui_music_screen_init 末尾调用）
 *        会自动注册：播放/停止/上一首/下一首/播放列表/进度条 的事件
 */
void music_player_attach_ui(void);

/**
 * @brief 播放当前歌曲（没加载过就先 loadfile）
 */
void music_player_play(void);

/**
 * @brief 停止播放，进度条归零
 */
void music_player_stop(void);

/**
 * @brief 暂停（保留播放进度），再次点播放键会从暂停处继续
 *        退出音乐页时用这个
 */
void music_player_pause(void);

/**
 * @brief 下一首（正在播放则切完继续播，未播放只切歌）
 */
void music_player_next(void);

/**
 * @brief 上一首（同上）
 */
void music_player_prev(void);

/**
 * @brief 选中第 idx 首（0~4）：会先停止当前播放，必须再点播放键
 * @param idx 歌曲下标，对应播放列表 roller 的 0~4
 */
void music_player_select(int idx);

/**
 * @brief 按百分比跳转（进度条用），pct = 0~100
 */
void music_player_seek_percent(int pct);

/**
 * @brief 正在播放？ true / false
 */
bool music_player_is_playing(void);

/**
 * @brief 当前歌曲下标（0~4）
 */
int music_player_get_index(void);

#endif

// video_player.c —— 用 mplayer 播视频（-vo fbdev2 直接画屏）：进度和音量
#include "video_player.h"
#include "ui.h"
#include "music_player.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>

/* ================= 可配置项 ================= */
#ifndef VIDEO_DIR
#define VIDEO_DIR       "/my/video"                 /* 视频目录 */
#endif

#define VIDEO_FIFO      "/tmp/mplayer_video_fifo"   /* 控制视频 mplayer 的命名管道 */
#define VIDEO_NUM       3                           /* 视频数量，和 roller 的 3 项一一对应 */
#define UI_TIMER_PERIOD 150                         /* 进度刷新周期 ms */
#define PROG_MAX        1000                        /* 进度条量程 0~1000，和音乐页保持一致 */
#define VIDEO_DEBUG     1                           /* 1 = 打印进度调试日志，调好后改 0 */

#define SCREEN_W        1024                        /* 屏幕宽，和 main.c 里 hor_res 一致 */
#define SCREEN_H        600                         /* 屏幕高，和 main.c 里 ver_res 一致 */

#define VIDEO_W         1024                        /* 视频区宽 */
#define VIDEO_H         470                         /* 视频区高 */

/*
 * 导航条高度是算出来的，不是随便填的：
 *   mplayer 的 fbdev2 一定把画面「垂直居中」，470 高的帧就落在屏幕 65~535。
 *   所以 535~600 这 65 行才是 LVGL 能独占、画面永远碰不到的地方。
 *   条高 65 → 0~14 放进度条，15~64 放 5 个按钮，全部露出来，一点不闪。
 *   （条再高就会伸进视频区，上半截被画面盖掉——上一版进度条消失就是这个原因）
 */
#define BAR_H           65

/* 视频滤镜——画面大小只看这一行
 *
 * 这里【绝对不能】用 expand 把画布补成整屏 1024x600！
 *   expand 会让 mplayer 每帧把整屏刷一遍，470 以下那条黑边会把 LVGL 的
 *   导航条一遍遍盖掉，就是"一闪一闪、一直抢屏幕上层"。
 *   只给 mplayer 一个 1024x470 的帧，它只写画面自己那几行。
 */
#define VIDEO_VF        "scale=1024:470"

/* 视频表：顺序必须和播放列表 roller 的 3 项一一对应
 *   roller 顺序                文件名
 *   0 华强卖瓜       ->        my.mp4
 *   1 警察对话       ->        fire.mp4
 *   2 刺客伍六七     ->        cike.mp4
 */
static const char *g_video_name[VIDEO_NUM] = {"华强卖瓜", "警察对话", "刺客伍六七"};
static const char *g_video_file[VIDEO_NUM] = {"my.mp4", "fire.mp4", "cike.mp4"};
static char        g_video_path[VIDEO_NUM][300];

/* mplayer 可执行文件候选路径，都不行再按 PATH 找 */
static const char *g_mplayer_bins[] = {
    "/usr/bin/mplayer",
    "/usr/local/bin/mplayer",
    "/bin/mplayer",
};

/* ================= 运行状态 ================= */
static int   g_fifo_fd = -1;             /* 写 pipe：给 mplayer 发命令 */
static int   g_out_fd  = -1;             /* 读 pipe：解析 ANS_ 输出 */
static pid_t g_mp_pid  = -1;
static pthread_t g_reader_tid;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static bool   g_loaded   = false;        /* mplayer 里是否 loadfile 过 */
static bool   g_playing  = false;
static double g_pos_sec  = 0.0;          /* 当前位置（秒），来自 ANS_TIME_POSITION */
static double g_len_sec  = 0.0;          /* 总时长（秒），来自 ANS_LENGTH */
static bool   g_seeking  = false;        /* 用户正在拖进度条 */
static int    g_cur_idx  = 1;            /* 默认第 1 个：警察对话 */

static lv_timer_t *g_ui_timer = NULL;
static lv_obj_t   *g_prog_hit = NULL;    /* 盖在进度条上的透明点击层 */
static lv_obj_t   *g_title_label = NULL; /* 顶栏中间显示片名的标签 */
#if VIDEO_DEBUG
static int         g_dbg_pos_cnt = 0;
#endif

/* ================= 内部：拼视频完整路径 ================= */
static void vid_build_paths(void)
{
    for(int i = 0; i < VIDEO_NUM; i++)
    {
        snprintf(g_video_path[i], sizeof(g_video_path[i]), "%s/%s", VIDEO_DIR, g_video_file[i]);

        if(access(g_video_path[i], R_OK) != 0)
        {
            printf("[video] 警告：第 %d 个（%s）文件不存在 -> %s\n",
                   i, g_video_name[i], g_video_path[i]);
            g_video_path[i][0] = '\0';
        }
        else
        {
            printf("[video] %d %s -> %s\n", i, g_video_name[i], g_video_path[i]);
        }
    }
}

/* ================= 内部：给 mplayer 发命令 ================= */
static void mp_cmd(const char *fmt, ...)
{
    char buf[640];
    va_list ap;

    if(g_fifo_fd < 0)
    {
        return;
    }

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf) - 2, fmt, ap);
    va_end(ap);
    strcat(buf, "\n");

    if(write(g_fifo_fd, buf, strlen(buf)) < 0)
    {
        perror("[video] write fifo");
    }
}

/* ================= 内部：解析 mplayer 输出线程 ================= */
static void *mp_reader_thread(void *arg)
{
    char line[512];
    FILE *fp;

    (void)arg;

    fp = fdopen(g_out_fd, "r");
    if(fp == NULL)
    {
        return NULL;
    }

    while(fgets(line, sizeof(line), fp) != NULL)
    {
        char *p = line;

        /* 去掉行首的 \r / 空格 / 制表符，避免控制字符导致匹配失败 */
        while(*p == '\r' || *p == ' ' || *p == '\t')
        {
            p++;
        }

        if(strncmp(p, "ANS_TIME_POSITION=", 18) == 0)
        {
            double v = atof(p + 18);

            pthread_mutex_lock(&g_lock);
            g_pos_sec = v;
            pthread_mutex_unlock(&g_lock);

#if VIDEO_DEBUG
            g_dbg_pos_cnt++;
            if((g_dbg_pos_cnt % 10) == 0)
            {
                double len;
                pthread_mutex_lock(&g_lock);
                len = g_len_sec;
                pthread_mutex_unlock(&g_lock);
                printf("[video] pos=%.1fs len=%.1fs\n", v, len);
            }
#endif
        }
        else if(strncmp(p, "ANS_LENGTH=", 11) == 0)
        {
            double v = atof(p + 11);

            pthread_mutex_lock(&g_lock);
            if(v > 0.1)
            {
                g_len_sec = v;
#if VIDEO_DEBUG
                printf("[video] 拿到总时长 len=%.1fs\n", v);
#endif
            }
            pthread_mutex_unlock(&g_lock);
        }
        else if(strstr(p, "EOF code") != NULL || strstr(p, "End of file") != NULL)
        {
            /* 播完了：回到"待播放"，画面保留最后一帧 */
            pthread_mutex_lock(&g_lock);
            g_playing = false;
            g_loaded  = false;
            g_pos_sec = 0.0;
            pthread_mutex_unlock(&g_lock);
        }
        else if(strstr(p, "rror") != NULL || strstr(p, "ailed") != NULL ||
                strstr(p, "annot") != NULL || strstr(p, "Unknown option") != NULL)
        {
            /* 只打印像报错的行，状态行不刷屏 */
            printf("[video] [mp] %s", p);
        }
    }

    fclose(fp);
    return NULL;
}

/* ================= 内部：界面刷新 ================= */
static void ui_refresh_btn(void)
{
    bool playing;

    pthread_mutex_lock(&g_lock);
    playing = g_playing;
    pthread_mutex_unlock(&g_lock);

    /* 播放中显示 ui_instart2（暂停图标），停止显示 ui_instop2（播放图标） */
    if(ui_instart2 != NULL)
    {
        if(playing)
        {
            lv_obj_clear_flag(ui_instart2, LV_OBJ_FLAG_HIDDEN);
        }
        else
        {
            lv_obj_add_flag(ui_instart2, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if(ui_instop2 != NULL)
    {
        if(playing)
        {
            lv_obj_add_flag(ui_instop2, LV_OBJ_FLAG_HIDDEN);
        }
        else
        {
            lv_obj_clear_flag(ui_instop2, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

/*
 * 顶栏中间的片名：和播放列表 roller 用同一个字体。
 * 切视频（左右键、播放列表、列表选中）都会调一次，保证名字和画面一致。
 */
static void ui_update_title(void)
{
    if(g_title_label == NULL)
    {
        return;
    }

    if(g_cur_idx < 0 || g_cur_idx >= VIDEO_NUM)
    {
        lv_label_set_text(g_title_label, "");
        return;
    }

    lv_label_set_text(g_title_label, g_video_name[g_cur_idx]);
}

/*
 * 底部导航条（进度条 + 5 个按钮）默认隐藏，点画面才唤出来，
 * 唤出来之后 5 秒没操作自动收回；条上任何操作都会重新计时。
 */
#define BAR_AUTO_HIDE_MS  5000

static lv_timer_t *g_bar_timer = NULL;

static void bar_hide(void)
{
    if(ui_Navigationbar != NULL)
    {
        lv_obj_add_flag(ui_Navigationbar, LV_OBJ_FLAG_HIDDEN);
    }
    if(g_bar_timer != NULL)
    {
        lv_timer_pause(g_bar_timer);
    }
}

static void bar_hide_cb(lv_timer_t *t)
{
    (void)t;
    bar_hide();
}

/* 显示导航条并重新计时 */
static void bar_show_timed(void)
{
    if(ui_Navigationbar == NULL)
    {
        return;
    }

    lv_obj_clear_flag(ui_Navigationbar, LV_OBJ_FLAG_HIDDEN);

    if(g_bar_timer != NULL)
    {
        lv_timer_reset(g_bar_timer);
        lv_timer_resume(g_bar_timer);
    }
}

/* 条上有任何操作（按钮/拖动进度条）都重新计时，别在手还没松开时收回去 */
static void ev_bar_activity(lv_event_t *e)
{
    (void)e;

    if(ui_Navigationbar == NULL || lv_obj_has_flag(ui_Navigationbar, LV_OBJ_FLAG_HIDDEN))
    {
        return;
    }
    if(g_bar_timer != NULL)
    {
        lv_timer_reset(g_bar_timer);
        lv_timer_resume(g_bar_timer);
    }
}

/* 导航条失去焦点（点到别的地方）就立刻收回 */
static void ev_bar_defocused(lv_event_t *e)
{
    (void)e;
    bar_hide();
}

/*
 * 顶栏焦点变化：片名和 Panel3/关闭键完全同步。
 * SquareLine 原来的 ui_event_toprqi2 只管那两个，这里补上片名。
 */
static void ev_toprqi2_focus(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);

    if(g_title_label == NULL)
    {
        return;
    }

    if(code == LV_EVENT_FOCUSED)
    {
        lv_obj_clear_flag(g_title_label, LV_OBJ_FLAG_HIDDEN);
    }
    else if(code == LV_EVENT_DEFOCUSED)
    {
        lv_obj_add_flag(g_title_label, LV_OBJ_FLAG_HIDDEN);
    }
}


/* ================= 内部：进度条刷新定时器（跑在 LVGL 线程里） ================= */
static void ui_timer_cb(lv_timer_t *timer)
{
    static bool last_playing = false;
    static int  ask_len_ticks = 0;      /* 多久问一次总时长（6 个 tick = 0.9 秒） */
    bool   playing;
    bool   loaded;
    double pos;
    double len;
    int    v;

    (void)timer;
    if(ui_Progressbar2 == NULL)
    {
        return;
    }

    pthread_mutex_lock(&g_lock);
    playing = g_playing;
    loaded  = g_loaded;
    pos     = g_pos_sec;
    len     = g_len_sec;
    pthread_mutex_unlock(&g_lock);

    /* 导航条的显隐交给"点画面唤出 / 超时收回"，这里不插手 */

    /* 播放状态变化：同步图标 */
    if(playing != last_playing)
    {
        last_playing = playing;
        ui_refresh_btn();
    }

    /* 关键：主动向 mplayer 要当前位置，不主动问它不会主动给 */
    if(playing)
    {
        mp_cmd("get_time_pos");
    }

    if(!loaded)
    {
        lv_slider_set_value(ui_Progressbar2, 0, LV_ANIM_OFF);
        return;
    }

    if(g_seeking)
    {
        return;                     /* 用户正在拖，别抢值 */
    }

    /*
     * 时长没拿到之前进度条不动。
     * 每 1 秒重问一次 ANS_LENGTH（150ms 问一次会把 FIFO 塞满），
     * 拿到时长后进度条就严格按 已播时长/总时长 走，和片子长度完全对齐。
     */
    if(len < 0.5)
    {
        if(++ask_len_ticks >= 6)
        {
            ask_len_ticks = 0;
            mp_cmd("get_time_length");
        }
        return;
    }
    ask_len_ticks = 0;

    v = (int)((pos * (double)PROG_MAX) / len + 0.5);
    if(v < 0)
    {
        v = 0;
    }
    if(v > PROG_MAX)
    {
        v = PROG_MAX;               /* 播完正好走到底 */
    }
    lv_slider_set_value(ui_Progressbar2, v, LV_ANIM_OFF);
}

/* ================= 事件回调 ================= */
static void ev_play_clicked(lv_event_t *e)
{
    (void)e;
    video_player_play();          /* ui_instop2（播放图标）点击 = 播放 */
}

static void ev_pause_clicked(lv_event_t *e)
{
    (void)e;
    video_player_pause();         /* ui_instart2（暂停图标）点击 = 暂停，画面定格 */
}

static void ev_back10_clicked(lv_event_t *e)
{
    (void)e;
    video_player_seek_rel(-10);   /* 左键：倒退 10 秒 */
}

static void ev_fwd10_clicked(lv_event_t *e)
{
    (void)e;
    video_player_seek_rel(10);    /* 右键：前进 10 秒 */
}

static void ev_close_pressed(lv_event_t *e)
{
    (void)e;
    video_player_pause();         /* 用 PRESSED：先暂停，再让 SquareLine 的回调跳回主页 */
}

/*
 * 点画面：
 *   左 1/7 单击 -> 倒退 5 秒
 *   右 1/7 单击 -> 前进 5 秒
 *   中间  单击 -> 暂停
 *   任意位置双击 -> 开始播放
 * 单击都延时 250ms 再执行，用来区分双击；同时会唤出导航条。
 */

#define TAP_DELAY_MS   250          /* 双击判定窗口 */

static lv_timer_t *g_tap_timer = NULL;   /* 单击延时执行用的定时器 */
static int         g_tap_zone  = 0;      /* 1=左 2=右 0=中间 */

/* 单击动作延时执行：250ms 内没有第二下，才真的做单击该做的事 */
static void ev_tap_single_cb(lv_timer_t *t)
{
    (void)t;
    g_tap_timer = NULL;

    if(g_tap_zone == 1)
    {
        video_player_seek_rel(-5);       /* 左边：倒退 5 秒 */
    }
    else if(g_tap_zone == 2)
    {
        video_player_seek_rel(5);        /* 右边：前进 5 秒 */
    }
    else
    {
        video_player_pause();            /* 中间：暂停，导航条图标同步变"开始" */
    }
}

static void ev_video_tap(lv_event_t *e)
{
    lv_indev_t *indev;
    lv_point_t  p;
    lv_area_t   a;
    lv_obj_t   *target = lv_event_get_target(e);
    int         w;
    int         zone = 0;

    /* 点画面都会唤出导航条，并重新计时 */
    bar_show_timed();

    /* 顺手把顶栏那套（灰色条、关闭键、片名）收回去 */
    if(ui_Panel3 != NULL)     lv_obj_add_flag(ui_Panel3, LV_OBJ_FLAG_HIDDEN);
    if(ui_inclose2 != NULL)   lv_obj_add_flag(ui_inclose2, LV_OBJ_FLAG_HIDDEN);
    if(g_title_label != NULL) lv_obj_add_flag(g_title_label, LV_OBJ_FLAG_HIDDEN);

    /* 250ms 内又来一下 -> 双击，取消待执行的单击，直接开播 */
    if(g_tap_timer != NULL)
    {
        lv_timer_del(g_tap_timer);
        g_tap_timer = NULL;
        video_player_play();             /* 双击开启，导航条图标同步变"暂停" */
        return;
    }

    /* 判断点在哪一侧 */
    indev = lv_indev_get_act();
    if(indev != NULL)
    {
        lv_indev_get_point(indev, &p);
        lv_obj_get_coords(target, &a);

        w = (int)lv_area_get_width(&a);
        if(w <= 0)
        {
            w = SCREEN_W;
            a.x1 = 0;
        }

        if(p.x - a.x1 < w / 7)
        {
            zone = 1;                    /* 左 1/7 */
        }
        else if(a.x2 - p.x < w / 7)
        {
            zone = 2;                    /* 右 1/7 */
        }
    }

    g_tap_zone  = zone;
    g_tap_timer = lv_timer_create(ev_tap_single_cb, TAP_DELAY_MS, NULL);
    lv_timer_set_repeat_count(g_tap_timer, 1);
}

static void ev_playlist_clicked(lv_event_t *e)
{
    lv_obj_t *roller = lv_event_get_target(e);
    int sel = (int)lv_roller_get_selected(roller);

    if(sel != g_cur_idx)
    {
        video_player_select(sel);       /* 换视频：停旧的 + 播新的 */
    }

    if(ui_Playlist2 != NULL)
    {
        lv_obj_add_flag(ui_Playlist2, LV_OBJ_FLAG_HIDDEN);
    }
}

static void ev_volume_changed(lv_event_t *e)
{
    int v;

    (void)e;
    if(ui_sound2 == NULL)
    {
        return;
    }
    v = (int)lv_slider_get_value(ui_sound2);
    mp_cmd("volume %d 1", v);           /* 末尾 1 = 绝对音量：0~100，0 就是静音 */
}

/*
 * LVGL 8 的 slider 有两个坑：
 *   1. 只在 PRESSING（拖动）时才改值，单点不跳；
 *   2. hit test 只认滑块圆点那一小块，点条中间收不到事件。
 * 所以自己按触摸坐标算百分比，再用一层透明点击层盖住整条进度条。
 */
static void prog_update_from_point(lv_event_t *e)
{
    lv_obj_t   *obj   = lv_event_get_target(e);
    lv_indev_t *indev = lv_indev_get_act();
    lv_point_t  p;
    lv_area_t   a;
    int         w;
    int         pct;

    if(indev == NULL || ui_Progressbar2 == NULL)
    {
        return;
    }

    lv_indev_get_point(indev, &p);
    lv_obj_get_coords(obj, &a);
    w = (int)lv_area_get_width(&a);
    if(w <= 0)
    {
        return;
    }

    pct = (int)(((p.x - a.x1) * 100) / w);
    if(pct < 0)
    {
        pct = 0;
    }
    if(pct > 100)
    {
        pct = 100;
    }
    lv_slider_set_value(ui_Progressbar2, pct * (PROG_MAX / 100), LV_ANIM_OFF);
}

static void ev_prog_pressed(lv_event_t *e)
{
    g_seeking = true;                  /* 按下：冻结自动刷新 */
    prog_update_from_point(e);
}

static void ev_prog_pressing(lv_event_t *e)
{
    prog_update_from_point(e);         /* 拖动中实时跟随手指 */
}

static void ev_prog_released(lv_event_t *e)
{
    int pct;

    (void)e;
    g_seeking = false;

    pct = (int)lv_slider_get_value(ui_Progressbar2) / (PROG_MAX / 100);
    video_player_seek_percent(pct);    /* 松手：跳到对应时间点 */
}

/*
 * 进入视频页：直接自动播放（默认是"警察对话"）。
 *   没加载过 -> loadfile 后开播
 *   暂停中   -> 继续播
 * 所以一进这个屏幕就有画面、有声音，不用再点一次播放。
 */
static void ev_screen_loaded(lv_event_t *e)
{
    bool playing;

    (void)e;

    pthread_mutex_lock(&g_lock);
    playing = g_playing;
    pthread_mutex_unlock(&g_lock);

    ui_refresh_btn();
    bar_hide();                      /* 进页面：导航条先收起来，点画面再唤出 */

    if(playing)
    {
        return;
    }

    video_player_play();             /* 进页面就自动开播 */

    printf("[video] 进入视频页：自动播放 %s\n", g_video_name[g_cur_idx]);
}

/* ================= 对外接口 ================= */
void video_player_attach_ui(void)
{
    if(ui_Progressbar2 == NULL)
    {
        return;
    }

    /*
     * 版面（600 高）：
     *   0   ~ 50   顶栏 ui_toprqi2，默认隐藏，点屏幕上边缘才浮出关闭键（不动它）
     *   0   ~ 65   黑边（mplayer 居中留出来的，LVGL 可以随便画）
     *   65  ~ 535  视频 1024x470（mplayer 只写这 470 行）
     *   535 ~ 600  导航条 65 高，默认隐藏，点画面才唤出、5 秒没操作自动收回
     */
    if(ui_Navigationbar != NULL)
    {
        lv_obj_set_height(ui_Navigationbar, BAR_H);                 /* 65 */
        lv_obj_align(ui_Navigationbar, LV_ALIGN_BOTTOM_MID, 0, 0);   /* 贴底：535~600 */
        lv_obj_add_flag(ui_Navigationbar, LV_OBJ_FLAG_HIDDEN);       /* 默认隐藏 */

        /*
         * 65 高的条里怎么排：
         *   0~15  进度条（放到条顶，整条都能看见）
         *   15~65 5 个按钮（原始图标 70 太大，缩小到 52 塞进去，不压进度条）
         */
        lv_obj_set_y(ui_Progressbar2, -24);

        lv_img_set_zoom(ui_inleft2,   190);        /* 70 * 190/256 ≈ 52 */
        lv_img_set_zoom(ui_inright2,  190);
        lv_img_set_zoom(ui_instart2,  190);
        lv_img_set_zoom(ui_instop2,   190);
        lv_img_set_zoom(ui_musiclist2,190);

        lv_obj_set_y(ui_inleft2,        8);
        lv_obj_set_y(ui_inright2,       8);
        lv_obj_set_y(ui_instart2,       8);
        lv_obj_set_y(ui_instop2,        8);
        lv_obj_set_y(ui_musiclist2,     8);
        lv_obj_set_y(ui_imgplaylist2,   8);        /* 这个图标本来就是 50，不用缩 */
    }

    /* 屏幕底色刷黑：视频区的空档是黑的，不会露出白底 */
    if(ui_video != NULL)
    {
        lv_obj_set_style_bg_color(ui_video, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(ui_video, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    }

    /*
     * 顶栏中间加片名，字体直接取播放列表 roller 的字体（两边一致）。
     * 和顶栏里另外两个器件（Panel3、关闭键）完全一样：默认隐藏，
     * 点到 ui_toprqi2 触发 FOCUSED 才一起显示，DEFOCUSED 一起收回。
     */
    if(ui_toprqi2 != NULL && g_title_label == NULL)
    {
        g_title_label = lv_label_create(ui_toprqi2);

        lv_obj_set_style_text_font(g_title_label,
                                   lv_obj_get_style_text_font(ui_Playlist2, LV_PART_MAIN),
                                   LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(g_title_label, lv_color_hex(0xFFFFFF),
                                    LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_align(g_title_label, LV_ALIGN_CENTER, 0, 0);   /* 顶栏正中 */
        lv_obj_add_flag(g_title_label, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_add_flag(g_title_label, LV_OBJ_FLAG_HIDDEN);   /* 默认隐藏，和另外两个器件一致 */

        ui_update_title();
    }

    /* 5 秒自动收回用的定时器，先暂停 */
    if(g_bar_timer == NULL)
    {
        g_bar_timer = lv_timer_create(bar_hide_cb, BAR_AUTO_HIDE_MS, NULL);
        lv_timer_pause(g_bar_timer);
    }

    /* roller 默认选中第 1 个：警察对话 */
    lv_roller_set_selected(ui_Playlist2, 1, LV_ANIM_OFF);

    /* 进度条量程放大，进度移动才顺滑 */
    lv_slider_set_range(ui_Progressbar2, 0, PROG_MAX);
    lv_slider_set_value(ui_Progressbar2, 0, LV_ANIM_OFF);

    /* 音量条：0~100，默认停在中间 50；最下面 = 0（静音），往上 = 变大 */
    if(ui_sound2 != NULL)
    {
        lv_slider_set_range(ui_sound2, 0, 100);
        lv_slider_set_value(ui_sound2, 50, LV_ANIM_OFF);
    }

    ui_refresh_btn();

    /* 这些回调都加在 SquareLine 生成的回调之后，图标切换仍由原回调负责 */
    lv_obj_add_event_cb(ui_instop2,  ev_play_clicked,  LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_instart2, ev_pause_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_inleft2,  ev_back10_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_inright2, ev_fwd10_clicked,  LV_EVENT_CLICKED, NULL);

    /* 点画面：不暂停，只把导航条唤出来 */
    lv_obj_add_flag(ui_voidenull, LV_OBJ_FLAG_CLICK_FOCUSABLE);   /* 点画面能收焦点 */
    lv_obj_add_event_cb(ui_voidenull, ev_video_tap, LV_EVENT_CLICKED, NULL);

    /* 导航条：任何操作都重新计时；失去焦点立刻收回 */
    lv_obj_add_event_cb(ui_Navigationbar, ev_bar_activity,  LV_EVENT_PRESSED,    NULL);
    lv_obj_add_event_cb(ui_Navigationbar, ev_bar_activity,  LV_EVENT_PRESSING,   NULL);
    lv_obj_add_event_cb(ui_Navigationbar, ev_bar_defocused, LV_EVENT_DEFOCUSED,  NULL);

    /* 顶栏：点它才会拿到焦点，片名和 Panel3/关闭键一起显、一起收 */
    lv_obj_add_flag(ui_toprqi2, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_add_event_cb(ui_toprqi2, ev_toprqi2_focus, LV_EVENT_ALL, NULL);

    /* 关闭视频页：先暂停（PRESSED 早于 CLICKED 的跳转） */
    lv_obj_add_event_cb(ui_inclose2, ev_close_pressed, LV_EVENT_PRESSED, NULL);

    /* 播放列表选视频 */
    lv_obj_add_event_cb(ui_Playlist2, ev_playlist_clicked, LV_EVENT_CLICKED, NULL);

    /* 音量条 */
    lv_obj_add_event_cb(ui_sound2, ev_volume_changed, LV_EVENT_VALUE_CHANGED, NULL);

    /* 从主页切回视频页：恢复控件栏状态 + 重画一遍 */
    lv_obj_add_event_cb(ui_video, ev_screen_loaded, LV_EVENT_SCREEN_LOADED, NULL);

    /* 进度条本体（只有滑块圆点能响应，作为兜底） */
    lv_obj_add_event_cb(ui_Progressbar2, ev_prog_pressed,  LV_EVENT_PRESSED,    NULL);
    lv_obj_add_event_cb(ui_Progressbar2, ev_prog_pressing, LV_EVENT_PRESSING,   NULL);
    lv_obj_add_event_cb(ui_Progressbar2, ev_prog_released, LV_EVENT_RELEASED,   NULL);
    lv_obj_add_event_cb(ui_Progressbar2, ev_prog_released, LV_EVENT_PRESS_LOST, NULL);

    /* 透明点击层：盖在进度条上方，整条都能点 */
    g_prog_hit = lv_obj_create(ui_Navigationbar);
    lv_obj_remove_style_all(g_prog_hit);
    /* 高度 20：比 15 的进度条宽一点，好点，又不压到下面的按钮 */
    lv_obj_set_size(g_prog_hit, lv_obj_get_width(ui_Progressbar2), 20);
    lv_obj_align_to(g_prog_hit, ui_Progressbar2, LV_ALIGN_CENTER, 0, 0);
    lv_obj_clear_flag(g_prog_hit, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_add_event_cb(g_prog_hit, ev_prog_pressed,  LV_EVENT_PRESSED,    NULL);
    lv_obj_add_event_cb(g_prog_hit, ev_prog_pressing, LV_EVENT_PRESSING,   NULL);
    lv_obj_add_event_cb(g_prog_hit, ev_prog_released, LV_EVENT_RELEASED,   NULL);
    lv_obj_add_event_cb(g_prog_hit, ev_prog_released, LV_EVENT_PRESS_LOST, NULL);
}

/* ================= 内部：启动一次 mplayer（指定 vo 和滤镜） ================= */
static int vid_try_start(const char *vo, const char *vf)
{
    int   pipefd[2];
    pid_t pid;
    int   status = 0;

    if(pipe(pipefd) != 0)
    {
        perror("[video] pipe");
        return -1;
    }

    pid = fork();
    if(pid < 0)
    {
        perror("[video] fork");
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }

    if(pid == 0)
    {
        char *argv[16];
        int n = 0;
        int devnull;

        argv[n++] = "mplayer";
        argv[n++] = "-slave";
        argv[n++] = "-idle";
        argv[n++] = "-input";
        argv[n++] = "file=" VIDEO_FIFO;
        argv[n++] = "-vo";
        argv[n++] = vo;
        argv[n++] = "-vf";
        argv[n++] = vf;
        argv[n++] = "-framedrop";      /* 解码跟不上就丢帧，保证音画同步 */
        argv[n++] = "-nolirc";
        argv[n++] = NULL;

        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[0]);
        close(pipefd[1]);

        devnull = open("/dev/null", O_RDONLY);
        if(devnull >= 0)
        {
            dup2(devnull, STDIN_FILENO);
            close(devnull);
        }

        for(int i = 0; i < (int)(sizeof(g_mplayer_bins) / sizeof(g_mplayer_bins[0])); i++)
        {
            execv(g_mplayer_bins[i], argv);
        }
        execvp("mplayer", argv);

        fprintf(stderr, "[video] 找不到 mplayer，execvp 失败：%s\n", strerror(errno));
        _exit(127);
    }

    /* ===== 父进程 ===== */
    close(pipefd[1]);

    usleep(300000);
    if(waitpid(pid, &status, WNOHANG) == pid)
    {
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        printf("[video] -vo %s 启动失败(exit=%d)\n", vo, code);
        close(pipefd[0]);
        return -1;
    }

    g_out_fd = pipefd[0];
    g_mp_pid = pid;
    return 0;
}

int video_player_init(void)
{
    static const char *vo_list[] = {"fbdev2", "fbdev"};
    int vo_i;
    int ok = -1;

    if(g_mp_pid > 0)
    {
        return 0;                     /* 已经初始化过 */
    }

    vid_build_paths();

    /* 1. 建 FIFO */
    if(access(VIDEO_FIFO, F_OK) == 0)
    {
        unlink(VIDEO_FIFO);
    }
    if(mkfifo(VIDEO_FIFO, 0666) != 0)
    {
        perror("[video] mkfifo");
        return -1;
    }

    /* 2. O_RDWR 打开 FIFO：不阻塞，同时让 mplayer 的 open(O_RDONLY) 立刻成功 */
    g_fifo_fd = open(VIDEO_FIFO, O_RDWR);
    if(g_fifo_fd < 0)
    {
        perror("[video] open fifo");
        return -1;
    }

    /* 3. 依次尝试几种 vo / 滤镜组合，谁先活下来用谁 */
    for(vo_i = 0; vo_i < (int)(sizeof(vo_list) / sizeof(vo_list[0])) && ok != 0; vo_i++)
    {
        ok = vid_try_start(vo_list[vo_i], VIDEO_VF);
        if(ok == 0)
        {
            printf("[video] 使用 -vo %s -vf %s\n", vo_list[vo_i], VIDEO_VF);
        }
    }

    if(ok != 0)
    {
        printf("[video] 视频 mplayer 起不来：检查 mplayer 是否安装、/dev/fb0 权限\n");
        printf("[video] 在板子上执行 mplayer -vo help，确认列表里有 fbdev2 或 fbdev\n");
        return -1;
    }

    pthread_create(&g_reader_tid, NULL, mp_reader_thread, NULL);

    g_ui_timer = lv_timer_create(ui_timer_cb, UI_TIMER_PERIOD, NULL);

    printf("[video] mplayer 已启动，pid=%d\n", (int)g_mp_pid);
    return 0;
}

/* ================= 播放控制 ================= */
void video_player_play(void)
{
    bool loaded;

    if(g_cur_idx < 0 || g_cur_idx >= VIDEO_NUM || g_video_path[g_cur_idx][0] == '\0')
    {
        printf("[video] 第 %d 个视频没有对应文件\n", g_cur_idx);
        return;
    }

    music_player_pause();            /* 别让音乐页和视频页同时出声 */

    ui_update_title();               /* 片名和当前索引对齐 */

    pthread_mutex_lock(&g_lock);
    loaded = g_loaded;
    pthread_mutex_unlock(&g_lock);

    if(ui_sound2 != NULL)
    {
        mp_cmd("volume %d 1", (int)lv_slider_get_value(ui_sound2));
    }

    if(!loaded)
    {
        mp_cmd("loadfile \"%s\"", g_video_path[g_cur_idx]);

        pthread_mutex_lock(&g_lock);
        g_loaded  = true;
        g_playing = true;
        g_pos_sec = 0.0;
        g_len_sec = 0.0;
        pthread_mutex_unlock(&g_lock);

        mp_cmd("get_time_length");
    }
    else
    {
        pthread_mutex_lock(&g_lock);
        g_playing = true;
        pthread_mutex_unlock(&g_lock);

        mp_cmd("pause 0");           /* 从暂停恢复 */
    }

    ui_refresh_btn();
}

void video_player_pause(void)
{
    bool playing;

    pthread_mutex_lock(&g_lock);
    playing = g_playing;
    pthread_mutex_unlock(&g_lock);

    if(!playing)
    {
        ui_refresh_btn();
        return;                      /* 本来就没在放 */
    }

    mp_cmd("pause 1");

    pthread_mutex_lock(&g_lock);
    g_playing = false;
    pthread_mutex_unlock(&g_lock);

    ui_refresh_btn();
}

void video_player_stop(void)
{
    mp_cmd("stop");

    pthread_mutex_lock(&g_lock);
    g_playing = false;
    g_loaded  = false;
    g_pos_sec = 0.0;
    g_len_sec = 0.0;                 /* 时长清掉，下一个视频重新取 */
    pthread_mutex_unlock(&g_lock);

    if(ui_Progressbar2 != NULL)
    {
        lv_slider_set_value(ui_Progressbar2, 0, LV_ANIM_OFF);
    }
    ui_refresh_btn();
}

void video_player_seek_rel(int sec)
{
    bool   loaded;
    bool   playing;
    double len;
    double pos;
    double target;

    pthread_mutex_lock(&g_lock);
    loaded  = g_loaded;
    playing = g_playing;
    len     = g_len_sec;
    pos     = g_pos_sec;
    pthread_mutex_unlock(&g_lock);

    if(!loaded || len < 0.5)
    {
        return;                      /* 还没加载/没拿到时长 */
    }

    target = pos + (double)sec;
    if(target < 0.0)
    {
        target = 0.0;
    }
    if(target > len - 0.3)
    {
        target = len - 0.3;          /* 别正好顶到最后，mplayer 会当成播完 */
    }

    mp_cmd("seek %.2f 2", target);   /* type=2：跳到绝对秒数，不会累积误差 */

    /* 暂停状态下拖动/跳转：mplayer 的 seek 会把暂停取消，这里立刻补回来 */
    if(!playing)
    {
        mp_cmd("pause 1");
    }

    pthread_mutex_lock(&g_lock);
    g_pos_sec = target;
    pthread_mutex_unlock(&g_lock);

    if(ui_Progressbar2 != NULL)
    {
        lv_slider_set_value(ui_Progressbar2,
                            (int)((target * (double)PROG_MAX) / len + 0.5),
                            LV_ANIM_OFF);
    }

    ui_refresh_btn();                /* 暂停时中间按钮仍然是"开始" */

#if VIDEO_DEBUG
    printf("[video] seek %.1fs -> %.1fs（%+ds，%s）\n", pos, target, sec,
           playing ? "播放中" : "保持暂停");
#endif
}

void video_player_seek_percent(int pct)
{
    bool   loaded;
    bool   playing;
    double len;
    double target;

    pthread_mutex_lock(&g_lock);
    loaded  = g_loaded;
    playing = g_playing;
    len     = g_len_sec;
    pthread_mutex_unlock(&g_lock);

    if(!loaded || len < 0.5)
    {
        return;
    }

    if(pct < 0)
    {
        pct = 0;
    }
    if(pct >= 100)
    {
        pct = 99;                    /* 100% 会直接结束，留一点余量 */
    }

    target = len * (double)pct / 100.0;
    mp_cmd("seek %.2f 2", target);

    /* 关键：暂停着拖进度条，画面停在目标那一帧，绝不自动播起来 */
    if(!playing)
    {
        mp_cmd("pause 1");
    }

    pthread_mutex_lock(&g_lock);
    g_pos_sec = target;
    pthread_mutex_unlock(&g_lock);

    ui_refresh_btn();                /* 中间按钮保持"开始"图标 */

#if VIDEO_DEBUG
    printf("[video] 拖进度条到 %d%% = %.1fs（%s）\n", pct, target,
           playing ? "播放中" : "保持暂停");
#endif
}

/*
 * 切视频统一走这里：旧视频停掉（进度归零）-> 换索引 -> 直接播新的
 */
static void video_switch_to(int idx)
{
    video_player_stop();

    g_cur_idx = ((idx % VIDEO_NUM) + VIDEO_NUM) % VIDEO_NUM;

    if(ui_Playlist2 != NULL)
    {
        lv_roller_set_selected(ui_Playlist2, g_cur_idx, LV_ANIM_OFF);
    }

    ui_update_title();               /* 顶栏片名换成新片子 */

    video_player_play();             /* 切完直接播，不用再点播放键 */
}

void video_player_select(int idx)
{
    if(idx < 0 || idx >= VIDEO_NUM)
    {
        return;
    }
    video_switch_to(idx);
}

bool video_player_is_playing(void)
{
    bool playing;

    pthread_mutex_lock(&g_lock);
    playing = g_playing;
    pthread_mutex_unlock(&g_lock);
    return playing;
}

int video_player_get_index(void)
{
    return g_cur_idx;
}

void video_player_deinit(void)
{
    if(g_ui_timer != NULL)
    {
        lv_timer_del(g_ui_timer);
        g_ui_timer = NULL;
    }

    if(g_fifo_fd >= 0)
    {
        mp_cmd("quit");
        close(g_fifo_fd);
        g_fifo_fd = -1;
    }

    if(g_mp_pid > 0)
    {
        for(int i = 0; i < 20; i++)
        {
            if(waitpid(g_mp_pid, NULL, WNOHANG) == g_mp_pid)
            {
                g_mp_pid = -1;
                break;
            }
            usleep(50000);
        }
    }

    g_out_fd = -1;
    unlink(VIDEO_FIFO);
}

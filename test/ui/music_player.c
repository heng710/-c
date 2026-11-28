// music_player.c —— 用 mplayer 子进程播音乐：播放暂停、切歌、音量、退出
#include "music_player.h"
#include "ui.h"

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
#ifndef MUSIC_DIR
#define MUSIC_DIR       "/my/music"            /* 歌曲目录 */
#endif

#define MPLAYER_FIFO    "/tmp/mplayer_fifo"    /* 控制 mplayer 的命名管道 */
#define SONG_NUM        5                      /* 歌曲数量，和 roller 的选项数量保持一致 */
#define UI_TIMER_PERIOD 150                    /* 进度条刷新周期 ms，越小越顺 */
#define PROG_MAX        1000                   /* 进度条量程 0~1000，比 0~100 平滑 10 倍 */
#define MUSIC_DEBUG     1                      /* 1 = 打印进度/时长调试日志，调好后改 0 */
#define VOL_MAX         100                    /* 音量条量程 0~100，和 mplayer 一致 */
#define VOL_DEFAULT     50                     /* 默认停在中间：50 */

/* mplayer 启动参数
 * 注意 1：这块板子的 MPlayer 1.3.0 不支持 -hr-seek，加了会报 Unknown option 直接退出
 *        MP3 用 seek x 2 定位本来就够准，所以不用高精度 seek
 * 注意 2：不要加 -quiet，它可能把 ANS_ 回应一起压掉，进度条就拿不到数据了
 */
#define MPLAYER_ARGS    "-slave", "-idle", \
                        "-input", "file=" MPLAYER_FIFO, \
                        "-vo", "null", \
                        "-nolirc"

/* mplayer 可执行文件候选路径，都不行再按 PATH 找 */
static const char *g_mplayer_bins[] = {
    "/usr/bin/mplayer",
    "/usr/local/bin/mplayer",
    "/bin/mplayer",
};

/* 歌曲表：顺序必须和播放列表 roller 的 5 项一一对应
 *   roller 顺序          文件名
 *   0  晴天        ->    qt.mp3
 *   1  泡沫        ->    paom.mp3
 *   2  开始懂了    ->    start.mp3
 *   3  唯一        ->    oen.mp3
 *   4  大城小爱    ->    city.mp3
 */
static const char *g_song_name[SONG_NUM]   = {"晴天", "泡沫", "开始懂了", "唯一", "大城小爱"};
static const char *g_song_artist[SONG_NUM] = {"周杰伦", "邓紫棋", "孙燕姿", "邓紫棋", "王力宏"};
static const char *g_song_file[SONG_NUM]   = {"qt.mp3", "paom.mp3", "start.mp3", "oen.mp3", "city.mp3"};

static char g_song_path[SONG_NUM][300];        /* 每首歌的完整路径 */

/* ================= 运行状态 ================= */
static int   g_fifo_fd = -1;                   /* 写 pipe：给 mplayer 发命令 */
static int   g_out_fd  = -1;                   /* 读 pipe：解析 mplayer 的 ANS_ 输出 */
static pid_t g_mp_pid  = -1;
static pthread_t g_reader_tid;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static bool   g_loaded   = false;              /* mplayer 里当前是否 loadfile 过 */
static bool   g_playing  = false;
static double g_pos_sec  = 0.0;                /* 当前播放位置（秒），来自 ANS_TIME_POSITION */
static double g_len_sec  = 0.0;                /* 总时长（秒），来自 ANS_LENGTH */

static bool   g_seeking  = false;              /* 用户正在拖进度条 */
static int    g_cur_idx  = 0;

static lv_timer_t *g_ui_timer = NULL;
static lv_obj_t   *g_prog_hit = NULL;           /* 盖在进度条上的透明点击层 */
static lv_obj_t   *g_cover    = NULL;           /* Container2 里的封面图，播放时原地旋转 */
static int32_t     g_cover_angle    = 0;        /* 旋转角度，单位 0.1 度 */
static bool        g_cover_spinning = false;
#if MUSIC_DEBUG
static int         g_dbg_pos_cnt    = 0;        /* 调试日志节流计数 */
#endif

/* ================= 内部：拼歌曲完整路径 ================= */
static void mp_build_paths(void)
{
    for(int i = 0; i < SONG_NUM; i++)
    {
        snprintf(g_song_path[i], sizeof(g_song_path[i]), "%s/%s", MUSIC_DIR, g_song_file[i]);

        if(access(g_song_path[i], R_OK) != 0)
        {
            printf("[music] 警告：第 %d 首（%s）文件不存在 -> %s\n",
                   i, g_song_name[i], g_song_path[i]);
            g_song_path[i][0] = '\0';
        }
        else
        {
            printf("[music] %d %s -> %s\n", i, g_song_name[i], g_song_path[i]);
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
        perror("[music] write fifo");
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

        /* 去掉行首的 \r / 空格 / 制表符，避免带控制字符导致匹配失败 */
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

#if MUSIC_DEBUG
            g_dbg_pos_cnt++;
            if((g_dbg_pos_cnt % 10) == 0)
            {
                double len;
                pthread_mutex_lock(&g_lock);
                len = g_len_sec;
                pthread_mutex_unlock(&g_lock);
                printf("[music] pos=%.1fs len=%.1fs\n", v, len);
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
#if MUSIC_DEBUG
                printf("[music] 拿到总时长 len=%.1fs\n", v);
#endif
            }
            pthread_mutex_unlock(&g_lock);
        }
        else if(strstr(p, "EOF code") != NULL || strstr(p, "End of file") != NULL)
        {
            /* 一首歌播完了，自动回到"待播放"状态 */
            pthread_mutex_lock(&g_lock);
            g_playing = false;
            g_loaded  = false;
            g_pos_sec = 0.0;
            pthread_mutex_unlock(&g_lock);
        }
        else if(strstr(p, "rror") != NULL || strstr(p, "ailed") != NULL ||
                strstr(p, "annot") != NULL)
        {
            /* 只打印像报错的行，状态行就不刷屏了 */
            printf("[mp] %s", p);
        }
    }

    fclose(fp);
    return NULL;
}

/* ================= 内部：封面旋转动画 ================= */
static void cover_anim_cb(void *var, int32_t v)
{
    g_cover_angle = v % 3600;                   /* 归一到 0~360 度 */
    /* 用 lv_img_set_angle 直接改图片角度，比改样式轻量，只重绘自身区域 */
    lv_img_set_angle((lv_obj_t *)var, (int16_t)g_cover_angle);
}

static void cover_spin(bool on)
{
    lv_anim_t a;

    if(g_cover == NULL)
    {
        return;
    }

    if(on)
    {
        if(g_cover_spinning)
        {
            return;                             /* 已经在转 */
        }

        lv_anim_init(&a);
        lv_anim_set_var(&a, g_cover);
        lv_anim_set_exec_cb(&a, cover_anim_cb);
        lv_anim_set_values(&a, g_cover_angle, g_cover_angle + 3600);   /* 从当前位置转一整圈 */
        lv_anim_set_time(&a, 4000);             /* 4 秒一圈，觉得慢就改小 */
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_path_cb(&a, lv_anim_path_linear);
        lv_anim_start(&a);

        g_cover_spinning = true;
    }
    else
    {
        if(!g_cover_spinning)
        {
            return;
        }

        lv_anim_del(g_cover, cover_anim_cb);    /* 停住，角度保持不动 */
        g_cover_spinning = false;
    }
}

/* ================= 内部：界面刷新 ================= */
static void ui_refresh_song(void)
{
    if(ui_Label25 != NULL)
    {
        lv_label_set_text(ui_Label25, g_song_name[g_cur_idx]);
    }
    if(ui_Label30 != NULL)
    {
        lv_label_set_text(ui_Label30, g_song_artist[g_cur_idx]);
    }
}

static void ui_refresh_btn(void)
{
    bool playing;

    pthread_mutex_lock(&g_lock);
    playing = g_playing;
    pthread_mutex_unlock(&g_lock);

    /* 播放中：显示 ui_instart；停止：显示 ui_instop（和你现有图标逻辑一致） */
    if(ui_instart != NULL)
    {
        if(playing)
        {
            lv_obj_clear_flag(ui_instart, LV_OBJ_FLAG_HIDDEN);
        }
        else
        {
            lv_obj_add_flag(ui_instart, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if(ui_instop != NULL)
    {
        if(playing)
        {
            lv_obj_add_flag(ui_instop, LV_OBJ_FLAG_HIDDEN);
        }
        else
        {
            lv_obj_clear_flag(ui_instop, LV_OBJ_FLAG_HIDDEN);
        }
    }

    cover_spin(playing);        /* 播放就转圈，暂停/停止就停 */
}

/* ================= 进度条刷新定时器（跑在 LVGL 线程里） ================= */
static void ui_timer_cb(lv_timer_t *timer)
{
    static bool last_playing = false;
    bool   playing;
    bool   loaded;
    double pos;
    double len;
    int    pct;

    (void)timer;
    if(ui_Progressbar == NULL)
    {
        return;
    }

    pthread_mutex_lock(&g_lock);
    playing = g_playing;
    loaded  = g_loaded;
    pos     = g_pos_sec;
    len     = g_len_sec;
    pthread_mutex_unlock(&g_lock);

    /* 播放状态变化时同步按钮图标 */
    if(playing != last_playing)
    {
        last_playing = playing;
        ui_refresh_btn();
    }

    /* 用户正在拖进度条，先不要抢值 */
    if(g_seeking)
    {
        return;
    }

    if(!loaded)
    {
        lv_slider_set_value(ui_Progressbar, 0, LV_ANIM_OFF);
        return;
    }

    /* ===== 关键：主动向 mplayer 要当前位置，不主动问它不会主动给 ===== */
    if(playing)
    {
        mp_cmd("get_time_pos");
    }

    if(len < 0.5)
    {
        /* 还没拿到总时长，再问一次 */
        mp_cmd("get_time_length");
        return;
    }

    pct = (int)((pos * (double)PROG_MAX) / len + 0.5);
    if(pct < 0)
    {
        pct = 0;
    }
    if(pct > PROG_MAX)
    {
        pct = PROG_MAX;
    }
    lv_slider_set_value(ui_Progressbar, pct, LV_ANIM_OFF);
}

/* ================= 事件回调 ================= */
/*
 * 音量条 ui_sound：竖着的滑条，值 0 在底部、100 在顶部。
 *   拖到最下面 -> volume 0 -> 静音；往上拖 -> 声音变大。
 * 末尾的 1 表示“绝对值”，否则 mplayer 会当成相对增减，永远拖不到 0。
 */
static void ev_music_volume(lv_event_t *e)
{
    int v;

    if(lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED || ui_sound == NULL)
    {
        return;
    }

    v = (int)lv_slider_get_value(ui_sound);
    mp_cmd("volume %d 1", v);
}

static void ev_play_clicked(lv_event_t *e)
{
    (void)e;
    music_player_play();      /* ui_instop（停止图标）点击 = 播放；暂停后点它是继续 */
}

static void ev_stop_clicked(lv_event_t *e)
{
    (void)e;
    music_player_pause();     /* ui_instart（play 图标）点击 = 暂停，进度条不回零 */
}

static void ev_prev_clicked(lv_event_t *e)
{
    (void)e;
    music_player_prev();
}

static void ev_next_clicked(lv_event_t *e)
{
    (void)e;
    music_player_next();
}

static void ev_close_clicked(lv_event_t *e)
{
    (void)e;
    music_player_pause();       /* 退出音乐页：暂停，进度保留，回来接着放 */
}

static void ev_playlist_clicked(lv_event_t *e)
{
    lv_obj_t *roller = lv_event_get_target(e);
    int sel = (int)lv_roller_get_selected(roller);

    if(sel != g_cur_idx)
    {
        music_player_select(sel);        /* 换歌：停止播放 + 改歌名歌手 + 进度归零 */
    }
    lv_obj_add_flag(ui_Playlist, LV_OBJ_FLAG_HIDDEN);   /* 选完收起列表，不想收就删掉这行 */
}

/*
 * LVGL 8 的 slider 有两个坑：
 *   1. 只在 PRESSING（拖动）时才改值，单点不跳；
 *   2. hit test 只认滑块圆点那一小块，点进度条中间收不到事件。
 * 所以这里自己按触摸坐标算百分比，并用一层透明点击层盖住整条进度条。
 */
static void prog_update_from_point(lv_event_t *e)
{
    lv_obj_t   *obj   = lv_event_get_target(e);
    lv_indev_t *indev = lv_indev_get_act();
    lv_point_t  p;
    lv_area_t   a;
    int         w;
    int         pct;

    if(indev == NULL)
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
    lv_slider_set_value(ui_Progressbar, pct * (PROG_MAX / 100), LV_ANIM_OFF);
}

static void ev_prog_pressed(lv_event_t *e)
{
    g_seeking = true;              /* 按下：冻结自动刷新，滑块值交给用户 */
    prog_update_from_point(e);
}

static void ev_prog_pressing(lv_event_t *e)
{
    prog_update_from_point(e);     /* 拖动过程中实时跟随手指 */
}

static void ev_prog_released(lv_event_t *e)
{
    int pct;

    (void)e;
    g_seeking = false;

    pct = (int)lv_slider_get_value(ui_Progressbar) / (PROG_MAX / 100);
    music_player_seek_percent(pct);     /* 松手：跳到对应时间点 */
}

/* ================= 对外接口 ================= */
void music_player_attach_ui(void)
{
    if(ui_Progressbar == NULL)
    {
        return;
    }

    /* 让 roller 的选中项和默认歌曲（晴天=0）保持一致 */
    lv_roller_set_selected(ui_Playlist, 0, LV_ANIM_OFF);
    lv_slider_set_range(ui_Progressbar, 0, PROG_MAX);      /* 量程放大，进度移动才顺滑 */
    lv_slider_set_value(ui_Progressbar, 0, LV_ANIM_OFF);

    /* 音量条：0~100，默认中间 50；最下 = 静音，往上 = 变大 */
    if(ui_sound != NULL)
    {
        lv_slider_set_range(ui_sound, 0, VOL_MAX);
        lv_slider_set_value(ui_sound, VOL_DEFAULT, LV_ANIM_OFF);
        lv_obj_add_event_cb(ui_sound, ev_music_volume, LV_EVENT_VALUE_CHANGED, NULL);
    }

    /*
     * 封面图：LVGL 里只有 lv_img 会响应 transform_angle，
     * 直接旋转 ui_Container2 这种容器是不生效的。
     * 所以把容器背景图关掉，在同一位置放一张 350x350 的 lv_img，
     * 绕自身中心旋转 = 原地转圈。
     */
    lv_obj_set_style_bg_img_opa(ui_Container2, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);

    /* 旋转时图片对角线会超出 350x350，放开裁剪才不会缺角 */
    lv_obj_add_flag(ui_Container2, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_add_flag(ui_Container1, LV_OBJ_FLAG_OVERFLOW_VISIBLE);

    g_cover = lv_img_create(ui_Container2);
    lv_img_set_src(g_cover, &ui_img_132318236);      /* assets/xpian (2).png，350x350 */
    lv_obj_center(g_cover);
    lv_obj_update_layout(ui_Container2);
    lv_img_set_pivot(g_cover, lv_obj_get_width(g_cover) / 2, lv_obj_get_height(g_cover) / 2);
    lv_img_set_antialias(g_cover, true);
    lv_obj_clear_flag(g_cover, LV_OBJ_FLAG_CLICKABLE);   /* 别挡住触摸 */

    ui_refresh_song();
    ui_refresh_btn();

    /* 注意：这些回调加在 SquareLine 生成的回调之后，图标切换仍由原回调负责 */
    lv_obj_add_event_cb(ui_instop,  ev_play_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_instart, ev_stop_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_inleft,  ev_prev_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_inright, ev_next_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_add_event_cb(ui_Playlist, ev_playlist_clicked, LV_EVENT_CLICKED, NULL);

    /* 关闭音乐页（原回调负责跳回主页，这里负责暂停音乐） */
    lv_obj_add_event_cb(ui_inclose, ev_close_clicked, LV_EVENT_CLICKED, NULL);

    /* 进度条本体（只有滑块圆点能响应，作为兜底） */
    lv_obj_add_event_cb(ui_Progressbar, ev_prog_pressed,  LV_EVENT_PRESSED,    NULL);
    lv_obj_add_event_cb(ui_Progressbar, ev_prog_pressing, LV_EVENT_PRESSING,   NULL);
    lv_obj_add_event_cb(ui_Progressbar, ev_prog_released, LV_EVENT_RELEASED,   NULL);
    lv_obj_add_event_cb(ui_Progressbar, ev_prog_released, LV_EVENT_PRESS_LOST, NULL);

    /*
     * 透明点击层：盖在进度条上方，整条都能点。
     * 只是输入用的辅助对象，不加任何样式，视觉上完全看不出来。
     */
    g_prog_hit = lv_obj_create(ui_music);
    lv_obj_remove_style_all(g_prog_hit);
    lv_obj_set_size(g_prog_hit, lv_obj_get_width(ui_Progressbar), 34);
    lv_obj_align_to(g_prog_hit, ui_Progressbar, LV_ALIGN_CENTER, 0, 0);
    lv_obj_clear_flag(g_prog_hit, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_add_event_cb(g_prog_hit, ev_prog_pressed,  LV_EVENT_PRESSED,    NULL);
    lv_obj_add_event_cb(g_prog_hit, ev_prog_pressing, LV_EVENT_PRESSING,   NULL);
    lv_obj_add_event_cb(g_prog_hit, ev_prog_released, LV_EVENT_RELEASED,   NULL);
    lv_obj_add_event_cb(g_prog_hit, ev_prog_released, LV_EVENT_PRESS_LOST, NULL);
}

int music_player_init(void)
{
    int   pipefd[2];
    pid_t pid;

    if(g_mp_pid > 0)
    {
        return 0;   /* 已经初始化过 */
    }

    mp_build_paths();

    /* 1. 建 FIFO（已存在先删掉，避免残留的旧管道） */
    if(access(MPLAYER_FIFO, F_OK) == 0)
    {
        unlink(MPLAYER_FIFO);
    }
    if(mkfifo(MPLAYER_FIFO, 0666) != 0)
    {
        perror("[music] mkfifo");
        return -1;
    }

    /* 2. 管道：接 mplayer 的 stdout，用来解析 ANS_ 信息 */
    if(pipe(pipefd) != 0)
    {
        perror("[music] pipe");
        return -1;
    }

    pid = fork();
    if(pid < 0)
    {
        perror("[music] fork");
        return -1;
    }

    if(pid == 0)
    {
        /* ===== 子进程：mplayer ===== */
        int devnull;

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

        /* 先试固定路径，再按 PATH 找 */
        for(int i = 0; i < (int)(sizeof(g_mplayer_bins) / sizeof(g_mplayer_bins[0])); i++)
        {
            execl(g_mplayer_bins[i], "mplayer", MPLAYER_ARGS, (char *)NULL);
        }
        execlp("mplayer", "mplayer", MPLAYER_ARGS, (char *)NULL);

        fprintf(stderr, "[music] 找不到 mplayer，execlp 失败：%s\n", strerror(errno));
        _exit(127);                                    /* execlp 失败 */
    }

    /* ===== 父进程 ===== */
    close(pipefd[1]);
    g_out_fd = pipefd[0];
    g_mp_pid = pid;

    /* O_RDWR 打开 FIFO 才不会阻塞，同时让 mplayer 的 open(O_RDONLY) 立刻成功 */
    g_fifo_fd = open(MPLAYER_FIFO, O_RDWR);
    if(g_fifo_fd < 0)
    {
        perror("[music] open fifo");
        return -1;
    }

    pthread_create(&g_reader_tid, NULL, mp_reader_thread, NULL);

    /* 等一下，确认 mplayer 真的起来了（没装/参数错会马上退出） */
    usleep(300000);
    {
        int status = 0;
        if(waitpid(g_mp_pid, &status, WNOHANG) == g_mp_pid)
        {
            int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
            g_mp_pid = -1;
            printf("[music] mplayer 启动失败(exit=%d)，看上面 [mp] 开头的输出定位原因\n", code);
            printf("[music] 常见原因：没装 mplayer / 音频设备打不开 / 参数不支持\n");
            return -1;
        }
    }

    g_ui_timer = lv_timer_create(ui_timer_cb, UI_TIMER_PERIOD, NULL);

    printf("[music] mplayer 已启动，pid=%d\n", (int)g_mp_pid);
    return 0;
}

void music_player_play(void)
{
    bool loaded;

    if(g_cur_idx < 0 || g_cur_idx >= SONG_NUM || g_song_path[g_cur_idx][0] == '\0')
    {
        printf("[music] 第 %d 首没有对应文件\n", g_cur_idx);
        return;
    }

    pthread_mutex_lock(&g_lock);
    loaded = g_loaded;
    pthread_mutex_unlock(&g_lock);

    if(!loaded)
    {
        mp_cmd("loadfile \"%s\"", g_song_path[g_cur_idx]);

        /* 每首新歌加载后，把滑条当前音量重新推一次（mplayer 换歌会沿用进程音量，这里保险） */
        if(ui_sound != NULL)
        {
            mp_cmd("volume %d 1", (int)lv_slider_get_value(ui_sound));
        }

        pthread_mutex_lock(&g_lock);
        g_loaded  = true;
        g_playing = true;
        g_pos_sec = 0.0;
        pthread_mutex_unlock(&g_lock);

        mp_cmd("get_time_length");
    }
    else
    {
        pthread_mutex_lock(&g_lock);
        g_playing = true;
        pthread_mutex_unlock(&g_lock);
        mp_cmd("pause 0");          /* 从暂停恢复 */
    }

    ui_refresh_btn();
}

void music_player_stop(void)
{
    mp_cmd("stop");                 /* mplayer -idle 下会回到空闲，等下一次 loadfile */

    pthread_mutex_lock(&g_lock);
    g_playing = false;
    g_loaded  = false;
    g_pos_sec = 0.0;
    g_len_sec = 0.0;            /* 时长也清掉，下一首会重新 get_time_length */
    pthread_mutex_unlock(&g_lock);

    if(ui_Progressbar != NULL)
    {
        lv_slider_set_value(ui_Progressbar, 0, LV_ANIM_OFF);
    }
    ui_refresh_btn();
}

void music_player_pause(void)
{
    bool playing;

    pthread_mutex_lock(&g_lock);
    playing = g_playing;
    pthread_mutex_unlock(&g_lock);

    if(!playing)
    {
        return;                 /* 本来就没在放，不用发命令 */
    }

    mp_cmd("pause 1");          /* 1 = 暂停，0 = 继续；位置保留，进度条不回零 */

    pthread_mutex_lock(&g_lock);
    g_playing = false;
    pthread_mutex_unlock(&g_lock);

    ui_refresh_btn();
}

/*
 * 切歌统一走这里：旧歌停掉（进度条归零）-> 换索引 -> 直接播新歌
 * 左右切歌、播放列表切歌行为完全一致
 */
static void music_switch_to(int idx)
{
    music_player_stop();                        /* 每首歌自己的进度，从 0 开始 */

    g_cur_idx = ((idx % SONG_NUM) + SONG_NUM) % SONG_NUM;
    lv_roller_set_selected(ui_Playlist, g_cur_idx, LV_ANIM_OFF);
    ui_refresh_song();

    music_player_play();                        /* 切完直接播，不需要再点播放键 */
}

void music_player_next(void)
{
    music_switch_to(g_cur_idx + 1);
}

void music_player_prev(void)
{
    music_switch_to(g_cur_idx - 1);
}

void music_player_select(int idx)
{
    if(idx < 0 || idx >= SONG_NUM)
    {
        return;
    }

    music_switch_to(idx);
}

void music_player_seek_percent(int pct)
{
    bool   loaded;
    double len;
    double target;

    pthread_mutex_lock(&g_lock);
    loaded = g_loaded;
    len    = g_len_sec;
    pthread_mutex_unlock(&g_lock);

    if(!loaded || len < 0.5)
    {
        return;                    /* 还没加载/没拿到时长，跳转没意义 */
    }

    if(pct < 0)
    {
        pct = 0;
    }
    if(pct > 100)
    {
        pct = 100;
    }

    target = len * (double)pct / 100.0;
    mp_cmd("seek %.2f 2", target);              /* type=2 绝对秒数跳转 */

    pthread_mutex_lock(&g_lock);
    g_pos_sec = target;
    pthread_mutex_unlock(&g_lock);
}

bool music_player_is_playing(void)
{
    bool playing;

    pthread_mutex_lock(&g_lock);
    playing = g_playing;
    pthread_mutex_unlock(&g_lock);
    return playing;
}

int music_player_get_index(void)
{
    return g_cur_idx;
}

void music_player_deinit(void)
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

    /* 等 mplayer 自己退出（收到 quit 后很快），最多等 1 秒 */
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

    /* 输出管道的 fd 由读线程读到 EOF 后自己 fclose(fp)，这里只是失效标记 */
    g_out_fd = -1;
    unlink(MPLAYER_FIFO);
}

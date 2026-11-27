/* =========================================================================
 * weather_client.c —— 板子端天气页刷新
 *
 * 板子完全不用 cJSON：服务器已经把它整理成一行管道符分隔的文本，
 * 这里只要按 '|' 拆开、把字段塞进对应的 label 就行。
 *
 * 一行长这样（服务器 weather.c 里的 build_line 负责拼）：
 *   @weather|23|45|2|东北风|晴|9/20|10/21|8/19|晴|多云|小雨
 *            |温度|湿度|风力|风向|天气|明温 |后温  |大后温|明天气|后天气|大后天气
 *
 * 三个注意点：
 *   1. 这里所有 lv_* 调用都发生在 LVGL 线程里（feed 由 chat_client 的
 *      lv_timer 60ms 轮询调进来），所以不需要加锁，也绝不能从接收线程直接调。
 *   2. ui_temp 用的是 ui_font_temp130（只管数字），所以只给它数字；
 *      "°" 和 "C" 是旁边两个独立 label（ui_Label12 / ui_Label13），不用动。
 *   3. ui_Variable / ui_Label19 用的是带中文的字体，直接写中文没问题。
 * ========================================================================= */

#include "ui.h"
#include "net_client.h"
#include "weather_client.h"

#include <stdio.h>
#include <string.h>

#define WF_NUM  12        /* 一行共 12 段：@weather + 11 个字段 */
#define WF_FLEN 24        /* 单个字段最长 */

static char g_f[WF_NUM][WF_FLEN];   /* 拆出来的字段 */

static const void *g_small_icon;    /* Image8/9/10 现在用的那张小图 */

/* 手工拆包：按 '|' 切，最多切 max 段，顺便把行尾的 \r\n 清掉 */
static int split_pipe(const char *s, char out[][WF_FLEN], int max)
{
    const char *p = s;
    int         n = 0;

    while (n < max && p != NULL && *p != '\0') {
        const char *q = strchr(p, '|');
        size_t      len;

        if (q == NULL)
            q = p + strlen(p);

        len = (size_t)(q - p);
        if (len > WF_FLEN - 1) len = WF_FLEN - 1;

        memcpy(out[n], p, len);
        out[n][len] = '\0';

        /* 去掉尾巴上的 \r 和 \n */
        while (len > 0 && (out[n][len - 1] == '\r' || out[n][len - 1] == '\n')) {
            len--;
            out[n][len] = '\0';
        }

        n++;
        if (*q == '\0')
            break;
        p = q + 1;
    }
    return n;
}

/* 天气文字 → 图片：
 *   雷 → 雷阵雨图   雨 → 大雨图   晴 → 晴天图   其他（阴/多云/雪/雾） → 多云图 */
static const void *icon_of(const char *info)
{
    if (info == NULL || info[0] == '\0')
        return &ui_img_duoyun_png;
    if (strstr(info, "雷") != NULL)  return &ui_img_leidian_png;
    if (strstr(info, "雨") != NULL)  return &ui_img_dayu_png;
    if (strstr(info, "晴") != NULL)  return &ui_img_qingtian_png;
    return &ui_img_duoyun_png;
}

/* 底部三张小图（ui_Image8/9/10）只用两张：
 *   实况是"晴"           → ui_img_uv_png（晴天图）
 *   阴 / 多云 / 其他任何天气 → ui_img_duoyun1_png（多云图）
 * 注意用 strcmp 精确比"晴"，因为接口会返回"晴转多云"这种，那种按多云处理 */
static const void *small_icon_of(const char *info)
{
    if (info != NULL && strcmp(info, "晴") == 0)
        return &ui_img_uv_png;
    return &ui_img_duoyun1_png;
}

/* 收到服务器那一行：拆包 + 刷控件 */
void weather_client_feed(const char *line)
{
    int n;

    if (line == NULL || line[0] != '@')
        return;

    n = split_pipe(line + 1, g_f, WF_NUM);      /* 第 0 段是 "weather" */
    if (n < WF_NUM)
        return;                                /* 字段不够，整行丢弃 */
    if (strcmp(g_f[0], "weather") != 0)
        return;                                /* 不是天气包（以后可能还有别的 @ 包） */

    /* 占位符 "--" 就别往数字 label 里塞了，留着旧值更好看 */
    if (strcmp(g_f[1], "--") != 0)  lv_label_set_text(ui_temp,     g_f[1]);   /* 温度 */
    if (strcmp(g_f[2], "--") != 0)  lv_label_set_text(ui_Label3,   g_f[2]);   /* 湿度 */
    if (strcmp(g_f[3], "--") != 0)  lv_label_set_text(ui_Label4,   g_f[3]);   /* 风力 */
    if (strcmp(g_f[4], "--") != 0)  lv_label_set_text(ui_Label19,  g_f[4]);   /* 风向 */
    if (strcmp(g_f[5], "--") != 0)  lv_label_set_text(ui_Variable, g_f[5]);   /* 天气文字 */
    if (strcmp(g_f[6], "--") != 0)  lv_label_set_text(ui_Label15,  g_f[6]);   /* 明天 */
    if (strcmp(g_f[7], "--") != 0)  lv_label_set_text(ui_Label22,  g_f[7]);   /* 后天 */
    if (strcmp(g_f[8], "--") != 0)  lv_label_set_text(ui_Label28,  g_f[8]);   /* 大后天 */

    /* 主图跟着实况天气换（四张图：晴/雨/雷/多云） */
    lv_img_set_src(ui_Image2, icon_of(g_f[5]));

    /* 底部三张小图只用两张：晴 → uv，其余 → duoyun1，三张同时换 */
    g_small_icon = small_icon_of(g_f[5]);
    lv_img_set_src(ui_Image8,  g_small_icon);
    lv_img_set_src(ui_Image9,  g_small_icon);
    lv_img_set_src(ui_Image10, g_small_icon);
}

/* 进天气页时向服务器要一份 */
void weather_client_request(void)
{
    /* 平时登录那条连接是留着的，直接用；真断了就重连一条，
     * 但要注意：这时候拿到的 fd 会变，chat_client 里的 fd 会自动重置 */
    if (!net_link_alive()) {
        if (net_link_open_raw() != 0)
            return;
    }

    net_link_send_json("weather");    /* 服务器 handle_line 里认这个纯文本请求 */
}

/* 停在天气页时，每 30 秒补问一次（防止某次推送漏了 / 服务器重启过） */
static void refresh_cb(lv_timer_t *t)
{
    (void)t;

    if (lv_scr_act() == ui_weather)
        weather_client_request();
}

/* 在 ui_weather_screen_init() 末尾调一次 */
void weather_client_init(void)
{
    /* 小图不再做轮换动画：只按实况天气在"晴天图 / 多云图"两张之间切，
     * 切换动作在 weather_client_feed() 里做，这里只需要那个补问定时器 */
    g_small_icon = &ui_img_duoyun1_png;
    lv_img_set_src(ui_Image8,  g_small_icon);
    lv_img_set_src(ui_Image9,  g_small_icon);
    lv_img_set_src(ui_Image10, g_small_icon);

    lv_timer_create(refresh_cb, 30000, NULL);
}

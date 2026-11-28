/* =========================================================================
 * chat_client.c —— 聊天页逻辑（按 fd 私聊 / 方括号身份 / 自己发自己也走服务器）
 * -------------------------------------------------------------------------
 * 服务器协议（一行一条，'\n' 结尾）：
 *
 *  1) 连上后服务器先告诉你自己是几号：   #4
 *
 *  2) 发消息（纯文本）：
 *        to:群:大家好      → 群聊，所有人收到
 *        to:5:nihao        → 只发给 fd 5（真私聊，别人收不到）
 *        to:me:nihao       → 发回给自己（"自己"会话走这条，真的绕服务器一圈）
 *
 *  3) 服务器回来的行，三段用 '|' 分开：
 *        [5]|群|nihao           fd 5 没声明名字，在群里说 nihao
 *        [6:xiaomei]|群|hi      fd 6 名字 xiaomei
 *        [6:xiaomei]|me|hi      私聊发给我
 *        !5 offline             fd 5 不在线
 *
 * 界面上显示成：  [6:xiaomei] hi      自己发的右边绿字，不带标签
 * ========================================================================= */

#include "ui.h"
#include "net_client.h"
#include "weather_client.h"     /* 收到 '@weather|...' 的行转给天气模块 */
#include "buzzer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define CONV_NUM   4
#define CONV_MSGS  30
#define MSG_LEN    128

#define MY_NAME    net_link_user()   /* 显示名 = 登录时的账号名（qqq 登进来就显示 qqq） */

/* 你那边的 fd 安排：开发板连上通常是 4，老李 5，小美 6。
 * 如果顺序变了，改这两个数字就行 —— 它决定"收到 fd=N 的私聊时进哪个会话"。 */
#define FD_LAOLI   5
#define FD_XIAOMEI 6

enum { CONV_LAOLI = 0, CONV_XIAOMEI = 1, CONV_SELF = 2, CONV_GROUP = 3 };

/* 发送时写在 to: 后面的目标：前两个是 fd 数字，自己用 me，群用 群 */
static const char *g_conv_target[CONV_NUM] = { "5", "6", "me", "群" };

/* 会话历史 */
static char          g_hist[CONV_NUM][CONV_MSGS][MSG_LEN];
static unsigned char g_mine[CONV_NUM][CONV_MSGS];
static int           g_hist_n[CONV_NUM];

static int          g_cur = -1;
static lv_timer_t  *g_poll_timer = NULL;
static int          g_inited = 0;
static int          g_named_fd = -1;   /* 已经为哪条连接做过初始化 */
static int          g_asked_fd = -1;   /* 已经向哪条连接问过"我是几号" */
static int          g_declared_fd = -1;/* 已经向哪条连接声明过账号名 */
static int          g_active   = 0;    /* 用户是不是已经点了某个会话（没点就别连） */

/* 服务器分给我的 fd（服务器连上就发 #4），用来认"自己"的消息 */
static int          g_my_fd = -1;

/* 选中高亮：4 个按钮 + 各自的原始底色 + 当前选中 */
static lv_obj_t   *g_btn[CONV_NUM];
static lv_color_t  g_btn_bg[CONV_NUM];
static int         g_sel = -1;

/* 未读小红点：每个会话按钮右上角挂一个小圆点，有新消息才亮，点了就灭 */
static lv_obj_t   *g_dot[CONV_NUM];

#define COLOR_SEL lv_color_hex(0x0A2F6B)     /* 选中：深蓝 */


/* =========================================================================
 * 连接
 * -------------------------------------------------------------------------
 * 只有用户进了聊天页、点了会话才去连（g_active 控制）。
 * 登录页那条连接是登录时建好的，登录成功后一直留着，
 * 这里直接复用它 —— 所以服务器看到的还是同一个 fd（第一个连上的是 4）。
 * ========================================================================= */
static void ensure_link(void)
{
    int fd;

    if (!net_link_alive() && net_link_open_raw() != 0)
        return;                             /* 连不上，等下一轮再试 */

    fd = net_link_fd();
    if (fd >= 0 && fd != g_named_fd)
    {
        g_named_fd  = fd;                   /* 换了新连接（重连/重建） */
        g_asked_fd  = -1;
        g_my_fd     = -1;                   /* 旧连接上的 fd 号作废 */
    }

    /* 已经连上但还不知道自己是几号 → 问服务器一次 "whoami"，它会回 "#4"。
     * 登录时那条 "#4" 可能被登录流程读走，所以这里必须能再问一次。 */
    if (fd >= 0 && g_my_fd < 0 && g_asked_fd != fd)
    {
        net_link_send_json("whoami");
        g_asked_fd = fd;
    }

    /* 把登录账号名告诉服务器（"name:qqq"）：以后群聊/私聊回包里
     * 的 [名字] 就是 qqq，而不是按 fd 猜出来的 zhang。每条连接只发一次。 */
    if (fd >= 0 && g_declared_fd != fd)
    {
        const char *user = net_link_user();

        if (user != NULL && user[0] != '\0')
        {
            char nbuf[64];
            snprintf(nbuf, sizeof(nbuf), "name:%s", user);
            if (net_link_send_json(nbuf) == 0)
                g_declared_fd = fd;
        }
    }
}


/* =========================================================================
 * 界面
 * ========================================================================= */

/* 贴一个气泡
 * -------------------------------------------------------------------------
 * 结构是"一行 + 一个圆角气泡"两层：
 *   row    —— 宽度铺满面板，用 flex 让里面的气泡靠左或靠右
 *   bubble —— 圆角、浅色底、内边距，宽度最多 72%，文字在里面自动换行
 * 字号统一用 montserrat_30（lv_conf.h 里 LV_FONT_MONTSERRAT_30 = 1，是开着的）
 * mine=1：自己发的，靠右、浅绿底；mine=0：别人发的，靠左、白底
 * ========================================================================= */
static void bubble_add(const char *text, int mine)
{
    lv_obj_t *row, *bubble, *label;
    lv_coord_t avail, maxw, tw;

    if (text == NULL) return;

    /* 量一下这行字有多宽，气泡就多宽（短句子不会撑成一条长条） */
    avail = lv_obj_get_content_width(ui_chathome);
    maxw  = avail * 72 / 100;
    tw    = lv_txt_get_width(text, (uint32_t)strlen(text),
                             &lv_font_montserrat_30, 0, LV_TEXT_FLAG_NONE);
    if (tw > maxw) tw = maxw;
    if (tw < 40)   tw = 40;

    /* ---- 外层一行：负责左右对齐 ---- */
    row = lv_obj_create(ui_chathome);
    lv_obj_remove_style_all(row);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_height(row, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row,
                          mine ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);

    /* ---- 气泡本体：圆角 + 浅底 + 内边距 ---- */
    bubble = lv_obj_create(row);
    lv_obj_remove_style_all(bubble);
    lv_obj_set_width(bubble, tw + 24);       /* 文字宽 + 左右各 12 的留白 */
    lv_obj_set_height(bubble, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(bubble, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(bubble,
                              mine ? lv_color_hex(0xD6F2CE) : lv_color_hex(0xFFFFFF),
                              LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(bubble, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(bubble, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_clear_flag(bubble, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(bubble, LV_OBJ_FLAG_CLICKABLE);

    /* ---- 文字 ---- */
    label = lv_label_create(bubble);
    lv_obj_set_width(label, tw);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);   /* 超过 tw 就换行 */
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_30, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(label, lv_color_hex(0x1A1A1A), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(label,
                                mine ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT,
                                LV_PART_MAIN | LV_STATE_DEFAULT);
}

static void conv_rebuild(void)
{
    int i;

    lv_obj_clean(ui_chathome);
    if (g_cur < 0) return;

    for (i = 0; i < g_hist_n[g_cur]; i++)
        bubble_add(g_hist[g_cur][i], g_mine[g_cur][i]);

    lv_obj_scroll_to_y(ui_chathome, LV_COORD_MAX, LV_ANIM_OFF);
}

static void hist_add(int idx, const char *text, int mine)
{
    if (idx < 0 || idx >= CONV_NUM) return;

    if (g_hist_n[idx] >= CONV_MSGS)
    {
        memmove(g_hist[idx][0], g_hist[idx][1],
                sizeof(g_hist[idx][0]) * (CONV_MSGS - 1));
        memmove(g_mine[idx], g_mine[idx] + 1,
                sizeof(g_mine[idx][0]) * (CONV_MSGS - 1));
        g_hist_n[idx] = CONV_MSGS - 1;
    }

    snprintf(g_hist[idx][g_hist_n[idx]], MSG_LEN, "%s", text);
    g_mine[idx][g_hist_n[idx]] = (unsigned char)(mine ? 1 : 0);
    g_hist_n[idx]++;

    if (idx == g_cur)
    {
        bubble_add(text, mine);
        lv_obj_scroll_to_y(ui_chathome, LV_COORD_MAX, LV_ANIM_OFF);
    }
    else if (!mine && g_dot[idx] != NULL)
    {
        /* 消息进了别的会话、用户没在看 → 那个按钮亮小红点 */
        lv_obj_clear_flag(g_dot[idx], LV_OBJ_FLAG_HIDDEN);
    }
}

/* 我自己的显示名 —— 优先用登录的账号名，其次是旧的 fd 默认表 */
static void my_name(char *out, size_t len)
{
    const char *user = net_link_user();

    /* 登录进来的账号：qqq 登进来就是 qqq，不再是 zhang */
    if (user != NULL && user[0] != '\0')
    {
        snprintf(out, len, "%s", user);
        return;
    }

    switch (g_my_fd)
    {
        case 4:  snprintf(out, len, "zhang");   return;
        case 5:  snprintf(out, len, "laoli");   return;
        case 6:  snprintf(out, len, "xiaomei"); return;
        default:
            if (g_my_fd > 0) snprintf(out, len, "user%d", g_my_fd);
            else             out[0] = '\0';
            return;
    }
}

/* 私聊进来时，按发送者是谁归到对应会话：
 * 先认"是不是自己"，再看名字（zhang/laoli/xiaomei），都不认识就丢群聊 */
static int conv_of_sender(int fd, const char *name)
{
    char me[24];

    my_name(me, sizeof(me));

    if (me[0] != '\0' && name != NULL && strcmp(name, me) == 0) return CONV_SELF;

    if (name != NULL)
    {
        if (strcmp(name, "laoli") == 0)   return CONV_LAOLI;
        if (strcmp(name, "xiaomei") == 0) return CONV_XIAOMEI;
    }

    if (fd >= 0 && fd == g_my_fd) return CONV_SELF;
    if (fd == FD_LAOLI)          return CONV_LAOLI;
    if (fd == FD_XIAOMEI)        return CONV_XIAOMEI;

    return CONV_GROUP;                     /* 认不出：当群聊显示，总比丢了强 */
}


/* =========================================================================
 * 解析服务器来的一行
 * -------------------------------------------------------------------------
 *   "[laoli]|群|bbbn"
 *      ① [laoli]    身份标签（账户名），界面上原样显示
 *      ② 群         (群聊) 或 me(点对点)
 *      ③ bbbn       内容
 *   名字就是身份：等于自己那个默认名 → 右边绿字
 * ========================================================================= */
static void handle_incoming(const char *line)
{
    const char *p = line;
    char        prefix[32];             /* [laoli] */
    char        target[16];             /* 群 / me */
    char        name[24];
    char        text[MSG_LEN];
    char        buf[MSG_LEN + 32];
    const char *bar1;
    const char *bar2;
    const char *bar3;
    const char *content;
    size_t      n;
    int         fd = -1;
    int         idx;

    if (line == NULL || line[0] == '\0') return;

    /* --- ①-0 天气包等其他 '@' 开头的行，交给天气模块处理，聊天这里直接放行 --- */
    if (p[0] == '@')
    {
        weather_client_feed(p);
        return;
    }

    /* --- ① 服务器告诉我"你是几号" --- */
    if (p[0] == '#')
    {
        g_my_fd = atoi(p + 1);
        return;
    }

    /* --- ② 对方不在线 --- */
    if (p[0] == '!')
    {
        char who[24];
        const char *sp;

        snprintf(who, sizeof(who), "%s", p + 1);
        sp = strchr(who, ' ');
        if (sp != NULL) *(char *)sp = '\0';

        snprintf(buf, sizeof(buf), "[%s OFFLINE]", who);
        hist_add((g_cur >= 0) ? g_cur : CONV_GROUP, buf, 0);
        return;
    }

    /* --- ③ 拆 [身份]|目标|内容|fd --- */
    bar1 = strchr(p, '|');
    if (bar1 == NULL)
    {
        hist_add(CONV_GROUP, line, 0);
        return;
    }

    bar2 = strchr(bar1 + 1, '|');
    if (bar2 == NULL) return;

    bar3    = strchr(bar2 + 1, '|');            /* 第 4 段可能没有（兼容旧格式） */
    content = bar2 + 1;

    /* 先把内容拷出来（后面拼显示文字还要用这块缓冲，不能直接指过去） */
    if (bar3 != NULL)
    {
        fd = atoi(bar3 + 1);
        n = (size_t)(bar3 - content);
        if (n > sizeof(text) - 1) n = sizeof(text) - 1;
        memcpy(text, content, n);
        text[n] = '\0';
    }
    else
    {
        snprintf(text, sizeof(text), "%s", content);
    }
    content = text;

    /* 身份标签：去掉 '[' ']' 之后就是名字 */
    n = (size_t)(bar1 - p);
    if (n > sizeof(prefix) - 1) n = sizeof(prefix) - 1;
    memcpy(prefix, p, n);
    prefix[n] = '\0';

    name[0] = '\0';
    {
        const char *q = prefix;
        size_t      m = 0;

        if (*q == '[') q++;
        while (*q != '\0' && *q != ']' && m < sizeof(name) - 1)
            name[m++] = *q++;
        name[m] = '\0';
    }

    /* target：群 / me */
    n = (size_t)(bar2 - bar1 - 1);
    if (n > sizeof(target) - 1) n = sizeof(target) - 1;
    memcpy(target, bar1 + 1, n);
    target[n] = '\0';

    /* 归哪个会话：群聊进群，私聊按发送者 */
    if (strcmp(target, "群") == 0) idx = CONV_GROUP;
    else                          idx = conv_of_sender(fd, name);

    /* 自己发自己的回显：就靠这一条显示（左边 [zhang] xxx），
     * 本地不再另记一条，所以不会重复 */

    /* 别人发来的：左边白底气泡，前面带 [名字] */
    snprintf(buf, sizeof(buf), "%s %s", prefix, content);
    hist_add(idx, buf, 0);
}


/* =========================================================================
 * 按钮
 * ========================================================================= */
static void btn_clear(int i)
{
    if (i < 0 || i >= CONV_NUM) return;
    lv_obj_set_style_bg_color(g_btn[i], g_btn_bg[i], LV_PART_MAIN | LV_STATE_DEFAULT);
}

/* 在会话按钮右上角挂一个红色小圆点（未读提示），先藏起来 */
static void dot_create(int i)
{
    lv_obj_t *d;

    if (i < 0 || i >= CONV_NUM || g_btn[i] == NULL) return;

    d = lv_obj_create(g_btn[i]);            /* 挂在按钮下面，跟着按钮走 */
    lv_obj_remove_style_all(d);
    lv_obj_set_size(d, 16, 16);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(d, lv_color_hex(0xE53935), LV_PART_MAIN | LV_STATE_DEFAULT);
    /* 挂到按钮右上角的外面去，别压在按钮文字上 */
    lv_obj_align(d, LV_ALIGN_TOP_RIGHT, 16, -10);
    lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);   /* 别抢按钮的点击 */
    lv_obj_clear_flag(d, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);

    g_dot[i] = d;
}

static void on_conv_click(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);

    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    if (idx < 0 || idx >= CONV_NUM) return;

    /* 上一个还原成原色，这个刷深蓝 —— 四个里只有一个深蓝 */
    if (g_sel >= 0 && g_sel != idx) btn_clear(g_sel);
    lv_obj_set_style_bg_color(g_btn[idx], COLOR_SEL, LV_PART_MAIN | LV_STATE_DEFAULT);
    g_sel = idx;
    g_cur = idx;

    g_active = 1;                       /* 进了聊天页，从现在起才允许连接/重连 */
    ensure_link();

    /* 点了这个会话，小红点灭掉 */
    if (g_dot[idx] != NULL)
        lv_obj_add_flag(g_dot[idx], LV_OBJ_FLAG_HIDDEN);

    lv_obj_clear_flag(ui_chathome, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(ui_TextArea3, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(ui_Button2,   LV_OBJ_FLAG_HIDDEN);

    conv_rebuild();
}

/* 点发送：拼 "to:目标:内容"。
 * "自己"也用 to:me 真发出去，服务器转回来，不再搞本地假记录 */
static void on_send_click(lv_event_t *e)
{
    const char *text;
    char        line[MSG_LEN + 40];

    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    if (g_cur < 0) return;

    text = lv_textarea_get_text(ui_TextArea3);
    if (text == NULL || text[0] == '\0') return;

    ensure_link();

    /* 内容里的 '|' 会打乱服务器回包的拆段，直接换掉 */
    snprintf(line, sizeof(line), "to:%s:%s", g_conv_target[g_cur], text);
    {
        char *bad = strchr(line, '|');
        while (bad != NULL) { *bad = '/'; bad = strchr(bad + 1, '|'); }
    }

    if (net_link_send_json(line) == 0)
    {
        /* 自己发的先本地记一条（右边绿气泡）。
         * "自己"那个会话是特例：服务器还会把它按你自己的 fd 回送一遍，
         * 那条回显在 handle_incoming 里照常显示（左边白气泡），
         * 所以自己发自己会看到"右边一条 + 左边一条"，这是故意的。 */
        hist_add(g_cur, text, 1);
    }
    else
    {
        hist_add(g_cur, "[NOT CONNECTED]", 0);
    }

    lv_textarea_set_text(ui_TextArea3, "");
}


/* =========================================================================
 * 轮询
 * ========================================================================= */
static void on_poll_timer(lv_timer_t *t)
{
    char line[256];
    static int tick = 0;

    (void)t;

    /* 每 40 次（约 2.4 秒）查一次连接，断了就重连。
     * 没进聊天页（g_active=0）时什么都不做，别抢登录那条连接 */
    if (++tick >= 40)
    {
        tick = 1;
        if (g_active) ensure_link();
    }

    while (net_link_poll(line, sizeof(line)))
    {
        if (line[0] == '\0') continue;
        handle_incoming(line);

        if (line[0] == '[')        // 只有 "[名字]|群|内容" / "[名字]|me|内容" 才响
            beep_once();

    }
}


/* =========================================================================
 * 初始化
 * ========================================================================= */
void chat_client_init(void)
{
    int i;

    if (g_inited) return;
    g_inited = 1;

    g_btn[CONV_LAOLI]   = ui_libotton;
    g_btn[CONV_XIAOMEI] = ui_meibotton;
    g_btn[CONV_SELF]    = ui_mybutton;
    g_btn[CONV_GROUP]   = ui_group;

    for (i = 0; i < CONV_NUM; i++)
        g_btn_bg[i] = lv_obj_get_style_bg_color(g_btn[i], LV_PART_MAIN | LV_STATE_DEFAULT);

    /* 每个会话按钮挂一个未读小红点；按钮要开"允许子对象画出边界"，
     * 否则那个点会被按钮裁掉一半 */
    for (i = 0; i < CONV_NUM; i++)
    {
        lv_obj_add_flag(g_btn[i], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        dot_create(i);
    }

    lv_obj_add_flag(ui_chathome, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(ui_chathome, LV_DIR_VER);
    lv_obj_set_flex_flow(ui_chathome, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(ui_chathome, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_row(ui_chathome, 6, LV_PART_MAIN | LV_STATE_DEFAULT);

    /* 输入框也放大到 30，跟气泡里一样大 */
    lv_obj_set_style_text_font(ui_TextArea3, &lv_font_montserrat_30,
                               LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_add_event_cb(ui_libotton,  on_conv_click, LV_EVENT_CLICKED, (void *)(intptr_t)CONV_LAOLI);
    lv_obj_add_event_cb(ui_meibotton, on_conv_click, LV_EVENT_CLICKED, (void *)(intptr_t)CONV_XIAOMEI);
    lv_obj_add_event_cb(ui_mybutton,  on_conv_click, LV_EVENT_CLICKED, (void *)(intptr_t)CONV_SELF);
    lv_obj_add_event_cb(ui_group,     on_conv_click, LV_EVENT_CLICKED, (void *)(intptr_t)CONV_GROUP);
    lv_obj_add_event_cb(ui_Button2,   on_send_click, LV_EVENT_CLICKED, NULL);

    g_poll_timer = lv_timer_create(on_poll_timer, 60, NULL);
    (void)g_poll_timer;

    /* 蜂鸣器初始化：导出 GPIO111、设输出、拉低（收到消息才响） */
    buzzer_init();

    /* 这里故意不连服务器：
     * 登录页要先用这条连接做登录校验，而第一个连上的 fd 是 4。
     * 如果这里先连了，登录就变成第二个 fd 5，序号就乱了。
     * 连接在用户点了第一个会话时（on_conv_click）才建。 */
}


/* =========================================================================
 * 关对话：回到刚进聊天页的样子
 * -------------------------------------------------------------------------
 * 右上角那个 close 点了之后，聊天页只剩左边 4 个蓝按钮，
 * 右边的消息面板、输入框、发送键、键盘全部藏起来，按钮也不再有深蓝高亮。
 * 历史消息不清，下次点同一个会话还能接着看。
 * ========================================================================= */
void chat_client_reset(void)
{
    int i;

    g_cur = -1;
    g_sel = -1;

    for (i = 0; i < CONV_NUM; i++) btn_clear(i);   /* 4 个按钮全部回到原色 */

    lv_obj_clean(ui_chathome);                     /* 面板里贴的标签全清掉 */
    lv_textarea_set_text(ui_TextArea3, "");        /* 输入框清空 */

    lv_obj_add_flag(ui_chathome,  LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(ui_TextArea3, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(ui_Button2,   LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(ui_Keyboard2, LV_OBJ_FLAG_HIDDEN);
}

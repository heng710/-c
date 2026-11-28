// chat.c —— 纯文本聊天，发给客户端的形式：[名字]|群/me|内容
#include "chat.h"
#include "../conn/conn.h"
#include "../user/user.h"

#include <unistd.h>

// to:群:内容    → 广播，除自己以外的人都能收到
// to:5:内容     → 只发 fd 5（真私聊，不在线就回 !5 offline）
// to:me:内容    → 发回自己（"自己"那个会话走这条，消息确实绕了服务器一圈）
// to:名字:内容  → 按名字找 fd（zhang/laoli/xiaomei/userN，或客户端声明的名字）

/* ===== 群聊最近几条 =====
 * 板子和 nc 的人不是同一时刻在线的，后进来的看不到之前的群聊。
 * 这里留最近 32 条群聊，谁第一次发消息（而且没账号）就补给他。 */
#define GRP_KEEP 32
#define GRP_LEN  420

static char g_grp[GRP_KEEP][GRP_LEN];
static int  g_grp_head  = 0;
static int  g_grp_count = 0;

static void group_backlog_push(int fd, const char *line)
{
    (void)fd;

    pthread_mutex_lock(&g_lock);
    {
        int idx = (g_grp_head + g_grp_count) % GRP_KEEP;

        if (g_grp_count >= GRP_KEEP)
        {
            g_grp_head = (g_grp_head + 1) % GRP_KEEP;
            g_grp_count--;
            idx = (g_grp_head + g_grp_count) % GRP_KEEP;
        }
        snprintf(g_grp[idx], GRP_LEN, "%s", line);
        g_grp_count++;
    }
    pthread_mutex_unlock(&g_lock);
}

/* 把最近 32 条群聊发给 fd（按时间顺序） */
void chat_group_backlog(int fd)
{
    char lines[GRP_KEEP][GRP_LEN];
    int  n = 0, i;

    pthread_mutex_lock(&g_lock);
    for (i = 0; i < g_grp_count; i++)
    {
        int idx = (g_grp_head + i) % GRP_KEEP;

        snprintf(lines[n++], GRP_LEN, "%s", g_grp[idx]);
    }
    pthread_mutex_unlock(&g_lock);

    for (i = 0; i < n; i++)
        send_line(fd, lines[i]);

    if (n > 0)
        printf("[群聊] 给 fd=%d 补发最近 %d 条群聊\n", fd, n);
}

void handle_plain_chat(int fd, const char *line)
{
    char        target[24] = "群";      // 默认群聊
    char        from[24];
    char        prefix[40];
    char        out[420];
    const char *content = line;
    const char *p, *c;
    size_t      n;
    int         dfd;
    int         is_self;

    // 拆 to:目标:内容（只切前两个 ':'，内容里再有 ':' 不影响）
    if (strncmp(line, "to:", 3) == 0)
    {
        p = line + 3;
        c = strchr(p, ':');
        if (c != NULL)
        {
            n = (size_t)(c - p);
            if (n > sizeof(target) - 1) n = sizeof(target) - 1;
            memcpy(target, p, n);
            target[n] = '\0';
            content = c + 1;
        }
    }

    // 内容里不能有 '|'，否则客户端拆段会错位
    {
        char *bad = strchr((char *)content, '|');
        if (bad != NULL) *bad = '/';
    }

    conn_display_name(fd, from, sizeof(from));
    snprintf(prefix, sizeof(prefix), "[%s]", from);

    // 1. 群聊
    if (strcmp(target, "群") == 0 || strcmp(target, "all") == 0 ||
        strcmp(target, "group") == 0)
    {
        snprintf(out, sizeof(out), "%s|群|%s\n", prefix, content);
        broadcast_raw(fd, out);         // 自己收不到（本地已经显示过）
        group_backlog_push(fd, out);    // 同时留一份，给后进来的人补看
        return;
    }

    // 2. 算出发给谁
    if (strcmp(target, "me") == 0 || strcmp(target, "self") == 0)
    {
        dfd = fd;                       // 发给自己
    }
    else if (target[0] >= '0' && target[0] <= '9')
    {
        int want = atoi(target);
        dfd = conn_has(want) ? want : -1;   // 数字 = fd，要先确认在线
    }
    else
    {
        dfd = conn_fd_by_display_name(target);  // 名字 → fd
    }

    if (dfd < 0)
    {
        /* 名字类的私聊（zhang / qqq / laoli 这种）：对方不在线就先进他的离线信箱，
         * 他下次登录成功时服务器自动补发。
         * 纯数字 fd 不缓存：fd 是临时的，人走了这号码可能已经给别人了。 */
        if (!(target[0] >= '0' && target[0] <= '9'))
            offline_push(target, from, content);

        snprintf(out, sizeof(out), "!%s offline\n", target);   // 只告诉发送者
        send_line(fd, out);
        printf("%s 私聊 %s：对方不在线，已存离线消息\n", prefix, target);
        return;
    }

    // 3. 单发（dfd 可能等于自己 → 自己发自己）
    is_self = (dfd == fd);
    snprintf(out, sizeof(out), "%s|me|%s\n", prefix, content);
    send_line(dfd, out);

    if (is_self)
        printf("%s 发给自己：%s\n", prefix, content);
    else
        printf("%s 私聊 → %s：%s\n", prefix, target, content);
}


/* =========================================================================
 * 离线消息信箱（内存里的环形队列）
 * -------------------------------------------------------------------------
 * 为什么放在服务器：客户端一断开就什么都不剩，只有服务器是"一直开着"的一方。
 * 存什么：收信人名字 + 拼好的整行 "[发信人]|me|内容\n"，补发时原样发出去，
 *         客户端不用改解析逻辑，看起来就跟刚收到一样。
 * 容量：64 条，满了丢最旧的（够课程/答辩用）。
 * ========================================================================= */
#define OFF_TOTAL 128
#define OFF_LEN   320
#define OFF_NAME  24

static struct {
    char to[OFF_NAME];
    char line[OFF_LEN];
} g_off[OFF_TOTAL];

static int g_off_head  = 0;      /* 最旧的一条在哪 */
static int g_off_count = 0;      /* 一共存了几条 */

void offline_push(const char *to, const char *from, const char *content)
{
    int idx, total;

    if (to == NULL || to[0] == '\0') return;

    pthread_mutex_lock(&g_lock);

    if (g_off_count >= OFF_TOTAL)                 /* 满了：丢最旧的一条 */
    {
        g_off_head = (g_off_head + 1) % OFF_TOTAL;
        g_off_count--;
    }

    idx = (g_off_head + g_off_count) % OFF_TOTAL;
    snprintf(g_off[idx].to,   OFF_NAME, "%s", to);
    snprintf(g_off[idx].line, OFF_LEN,  "[%s]|me|%s\n", from, content);
    g_off_count++;
    total = g_off_count;

    pthread_mutex_unlock(&g_lock);

    printf("[离线] 给 %s 存了一条，信箱共 %d 条\n", to, total);
}

/* 某人登录成功 → 把信箱里属于他的消息按顺序发出去，然后清掉 */
void offline_flush(int fd, const char *name)
{
    char lines[OFF_TOTAL][OFF_LEN];
    int  n = 0, i, k;

    if (name == NULL || name[0] == '\0') return;

    pthread_mutex_lock(&g_lock);

    for (i = 0; i < g_off_count; i++)             /* 先把他那几条抄出来 */
    {
        int idx = (g_off_head + i) % OFF_TOTAL;

        if (strcmp(g_off[idx].to, name) == 0)
            snprintf(lines[n++], OFF_LEN, "%s", g_off[idx].line);
    }

    k = 0;                                        /* 剩下的往前压，等于删掉他的 */
    for (i = 0; i < g_off_count; i++)
    {
        int idx = (g_off_head + i) % OFF_TOTAL;

        if (strcmp(g_off[idx].to, name) != 0)
        {
            int dst = (g_off_head + k) % OFF_TOTAL;

            if (dst != idx) g_off[dst] = g_off[idx];
            k++;
        }
    }
    g_off_count = k;

    pthread_mutex_unlock(&g_lock);

    for (i = 0; i < n; i++)                       /* 锁外面发，别卡着别人 */
        send_line(fd, lines[i]);

    if (n > 0)
        printf("[离线] %s 登录，补发 %d 条\n", name, n);
}


/* =========================================================================
 * 后台补发线程：人一上线就把他的离线消息推过去，不用等他先说话
 * -------------------------------------------------------------------------
 * 每 100ms 扫一遍在线连接：
 *   - 名字连续稳定 2 拍（约 200ms）后，把他名下的离线消息发掉；
 *   - 没账号的连接（Linux 上 nc 连进来的那种）顺便把最近群聊补一次。
 *
 * 为什么不是"连上就发"：开发板刚连上那一瞬间会被临时排成 laoli，
 * 几百毫秒内它就会发 weather 把自己摘出去。等两拍再发，
 * 就不会把别人的离线消息错塞给板子。
 * ========================================================================= */
#define OFF_TICK_MS      100
#define OFF_STABLE_TICKS 2

typedef struct {
    int  fd;
    char name[24];
    int  ticks;
    int  replay;        /* 群聊补过没有 */
} watch_t;

static watch_t g_watch[MAX_CONN];

static void *offline_worker(void *arg)
{
    (void)arg;

    while (1)
    {
        int fds[MAX_CONN], n, i, k;

        usleep(OFF_TICK_MS * 1000);
        n = conn_snapshot(fds, MAX_CONN);

        for (i = 0; i < n; i++)
        {
            char name[24] = {0};
            char acct[32] = {0};
            watch_t *w = NULL;
            int  has_acct;

            conn_display_name(fds[i], name, sizeof(name));
            has_acct = (user_name_by_fd(fds[i], acct, sizeof(acct)) && acct[0] != '\0');

            for (k = 0; k < MAX_CONN; k++)                  /* 找这条连接的记录 */
                if (g_watch[k].fd == fds[i]) { w = &g_watch[k]; break; }

            if (w == NULL)                                  /* 第一次见，占个空位 */
            {
                for (k = 0; k < MAX_CONN; k++)
                {
                    if (g_watch[k].fd == 0)
                    {
                        w = &g_watch[k];
                        w->fd     = fds[i];
                        w->name[0] = '\0';
                        w->ticks  = 0;
                        w->replay = 0;
                        break;
                    }
                }
            }
            if (w == NULL) continue;

            if (strcmp(w->name, name) != 0)                 /* 名字变了：重新计数 */
            {
                snprintf(w->name, sizeof(w->name), "%s", name);
                w->ticks = 0;
            }
            else
            {
                w->ticks++;
            }

            if (w->ticks < OFF_STABLE_TICKS) continue;      /* 还没稳定，下一拍再说 */

            if (name[0] != '\0')
                offline_flush(fds[i], name);                /* 发给"显示名"的信箱（laoli/xiaomei） */
            if (acct[0] != '\0')
                offline_flush(fds[i], acct);                /* 发给"账号名"的信箱（zhang/qqq） */

            if (!has_acct && !w->replay)                    /* nc 进来的：补最近群聊 */
            {
                w->replay = 1;
                chat_group_backlog(fds[i]);
            }
        }

        for (k = 0; k < MAX_CONN; k++)                      /* 断了的清掉 */
            if (g_watch[k].fd > 0 && !conn_has(g_watch[k].fd))
                g_watch[k].fd = 0;
    }

    return NULL;
}

void chat_offline_worker_start(void)
{
    pthread_t tid;

    if (pthread_create(&tid, NULL, offline_worker, NULL) != 0)
    {
        printf("[离线] 补发线程没起来\n");
        return;
    }
    pthread_detach(tid);
}

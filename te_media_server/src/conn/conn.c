// conn.c —— 在线连接表 + fd/名字互查 + 按连接顺序发名字
#include "conn.h"
#include "../user/user.h"

/* ========================= 名字位（laoli / xiaomei）=========================
 * 规则（用户定的）：
 *   只有这一块开发板，其他人都用 nc 连上来。
 *   按"谁先连上来"排队：跳过开发板之后，第 1 个 = laoli，第 2 个 = xiaomei，
 *   第 3 个往后不设别名，就显示 user5 / user6 这种（板子那头归到「陌生人」会话）。
 * 开发板靠"发没发 weather"认出来：发过天气请求的那条连接就是板子，它不占名字位。
 * 任何一次连接/断开/认出板子，都会重排一遍，所以两个私聊的人一定在。
 * fd 号（4、5、6…）只用来查表，不参与身份判断。
 * ========================================================================= */
#define ALIAS_SLOTS 2

static const char *g_alias_name[ALIAS_SLOTS] = { "laoli", "xiaomei" };

typedef struct {
    int fd;
    int order;      /* 连上来的先后顺序，越小越早 */
    int board;      /* 1 = 已判定是开发板 */
    int replayed;   /* 1 = 已经给他补发过群聊/离线消息 */
} peer_t;

static peer_t          g_peer[MAX_CONN];
static int             g_peer_n     = 0;
static int             g_order_next = 0;
static pthread_mutex_t g_peer_lock  = PTHREAD_MUTEX_INITIALIZER;

static int peer_index(int fd)        /* 调用前持锁 */
{
    int i;
    for (i = 0; i < g_peer_n; i++)
        if (g_peer[i].fd == fd) return i;
    return -1;
}

/* 名字清空：让 display_name 退回"登录账号 → userN"的兜底 */
void conn_clear_name(int fd)
{
    int i;

    pthread_mutex_lock(&g_lock);
    for (i = 0; i < g_conn_n; i++)
    {
        if (g_conn[i] == fd) { g_conn_name[i][0] = '\0'; break; }
    }
    pthread_mutex_unlock(&g_lock);
}

/* 按连接顺序重排名字：这块会在加连接 / 断连接 / 认出板子 / 登录后各调一次 */
static void alias_refresh(void)
{
    peer_t tmp[MAX_CONN];
    int    n, i, j, k = 0;

    pthread_mutex_lock(&g_peer_lock);
    n = g_peer_n;
    memcpy(tmp, g_peer, sizeof(peer_t) * n);
    pthread_mutex_unlock(&g_peer_lock);

    /* 按 order 排一下（数量很少，冒泡足够） */
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++)
            if (tmp[j].order < tmp[i].order) { peer_t t = tmp[i]; tmp[i] = tmp[j]; tmp[j] = t; }

    printf("        服务器（共 %d 条连接）：\n", n);

    for (i = 0; i < n; i++)
    {
        char        acct[32] = "";
        const char *want = NULL;
        int         alias_idx = -1;

        /* 登录过的连接有账号名（qqq 这种） */
        if (user_name_by_fd(tmp[i].fd, acct, sizeof(acct)) && acct[0] != '\0')
            want = acct;

        if (!tmp[i].board)
        {
            if (k < ALIAS_SLOTS) { alias_idx = k; want = g_alias_name[k]; }
            k++;                                    /* 只有非板子才占用先后顺序 */
        }

        if (want != NULL)
            conn_set_name(tmp[i].fd, want);
        else
            conn_clear_name(tmp[i].fd);

        if (tmp[i].board)
            printf("[名字位]   fd=%-3d 开发板      → %s\n", tmp[i].fd, want ? want : "(账号名)");
        else if (alias_idx >= 0)
            printf("[名字位]   fd=%-3d 第 %d 个聊天 → %s\n", tmp[i].fd, k, g_alias_name[alias_idx]);
        else
            printf("[名字位]   fd=%-3d 第 %d 个聊天 → 陌生人（%s）\n",
                   tmp[i].fd, k, want ? want : "userN");
    }
}

int conn_is_board(int fd)
{    int i, ret = 0;

    pthread_mutex_lock(&g_peer_lock);
    i = peer_index(fd);
    if (i >= 0 && g_peer[i].board) ret = 1;
    pthread_mutex_unlock(&g_peer_lock);

    return ret;
}

/* 抄一份当前在线连接（给"离线消息补发"的后台线程用，别在锁里 send） */
int conn_snapshot(int *fds, int max)
{
    int i, n = 0;

    pthread_mutex_lock(&g_lock);
    for (i = 0; i < g_conn_n && n < max; i++)
        fds[n++] = g_conn[i];
    pthread_mutex_unlock(&g_lock);

    return n;
}

/* 这条连接第一次发消息时返回 1（之后一直返回 0）。
 * 用来给"刚连进来的人"补发一次群聊和离线消息，别每次都补。 */
int conn_group_backlog_once(int fd)
{
    int i, first = 0;

    pthread_mutex_lock(&g_peer_lock);
    i = peer_index(fd);
    if (i >= 0 && !g_peer[i].replayed)
    {
        g_peer[i].replayed = 1;
        first = 1;
    }
    pthread_mutex_unlock(&g_peer_lock);

    return first;
}

/* 判定成开发板：从名字位里摘出去（谁发的 weather 谁就是板子） */
void conn_mark_board(int fd)
{
    int i, was_board = 0;

    pthread_mutex_lock(&g_peer_lock);
    i = peer_index(fd);
    if (i >= 0)
    {
        was_board = g_peer[i].board;
        g_peer[i].board = 1;
    }
    pthread_mutex_unlock(&g_peer_lock);

    if (!was_board)
        printf("服务器 fd=%d 发过 weather,判定为开发板\n", fd);

    alias_refresh();
}

/* 登录成功后调一下：把账号名接上，名字位也重排一次 */
void conn_login(int fd)
{
    alias_refresh();
    (void)fd;
}

/* 断开：记录删掉，名字位让给后面的人 */
void conn_peer_remove(int fd)
{
    int i;

    pthread_mutex_lock(&g_peer_lock);
    i = peer_index(fd);
    if (i >= 0)
    {
        g_peer_n--;
        g_peer[i] = g_peer[g_peer_n];
    }
    pthread_mutex_unlock(&g_peer_lock);

    alias_refresh();
}

// 新连接登记（accept 之后调）
void conn_add(int fd)
{
    int i;

    pthread_mutex_lock(&g_lock);
    for (i = 0; i < g_conn_n; i++)          // 已经在表里就别重复加
        if (g_conn[i] == fd) break;

    if (i == g_conn_n && g_conn_n < MAX_CONN)
    {
        g_conn_name[g_conn_n][0] = '\0';    // 名字还没声明
        g_conn[g_conn_n++] = fd;
    }
    pthread_mutex_unlock(&g_lock);

    /* 排进"连接顺序"队列，再重排一次名字 */
    pthread_mutex_lock(&g_peer_lock);
    if (peer_index(fd) < 0 && g_peer_n < MAX_CONN)
    {
        g_peer[g_peer_n].fd       = fd;
        g_peer[g_peer_n].order    = g_order_next++;
        g_peer[g_peer_n].board    = 0;
        g_peer[g_peer_n].replayed = 0;
        g_peer_n++;
    }
    pthread_mutex_unlock(&g_peer_lock);

    alias_refresh();
}

// 断开时摘掉（末尾元素填坑，不用挪整段）
void conn_del(int fd)
{
    int i;

    pthread_mutex_lock(&g_lock);
    for (i = 0; i < g_conn_n; i++)
    {
        if (g_conn[i] == fd)
        {
            g_conn_n--;
            g_conn[i] = g_conn[g_conn_n];
            memcpy(g_conn_name[i], g_conn_name[g_conn_n], sizeof(g_conn_name[0]));
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);

    /* 名字位也一并让出来（在 g_lock 外面调，conn_peer_remove 自己加锁） */
    conn_peer_remove(fd);
}

// 客户端发 "name:xxx" 时记名字（重复声明就覆盖）
void conn_set_name(int fd, const char *name)
{
    int i;

    if (name == NULL || name[0] == '\0') return;

    pthread_mutex_lock(&g_lock);
    for (i = 0; i < g_conn_n; i++)
    {
        if (g_conn[i] == fd)
        {
            snprintf(g_conn_name[i], sizeof(g_conn_name[i]), "%s", name);
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
}

// fd → 声明名（拷出来，别把锁里的地址带出去）
void conn_name_by_fd(int fd, char *out, size_t len)
{
    int i;

    out[0] = '\0';
    pthread_mutex_lock(&g_lock);
    for (i = 0; i < g_conn_n; i++)
    {
        if (g_conn[i] == fd)
        {
            snprintf(out, len, "%s", g_conn_name[i]);
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
}

// 声明名 → fd，找不到返回 -1
int conn_fd_by_name(const char *name)
{
    int i, fd = -1;

    if (name == NULL || name[0] == '\0') return -1;

    pthread_mutex_lock(&g_lock);
    for (i = 0; i < g_conn_n; i++)
    {
        if (g_conn_name[i][0] != '\0' && strcmp(g_conn_name[i], name) == 0)
        {
            fd = g_conn[i];
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);

    return fd;
}

// 这个 fd 还在线吗（1 在 / 0 不在）
int conn_has(int fd)
{
    int i, ret = 0;

    pthread_mutex_lock(&g_lock);
    for (i = 0; i < g_conn_n; i++)
    {
        if (g_conn[i] == fd) { ret = 1; break; }
    }
    pthread_mutex_unlock(&g_lock);

    return ret;
}

// fd → 显示名：先看表里给的名字（laoli/xiaomei/账号名），再看登录账号，最后 userN
void conn_display_name(int fd, char *out, size_t len)
{
    char declared[24];
    char acct[32];

    out[0] = '\0';

    conn_name_by_fd(fd, declared, sizeof(declared));
    if (declared[0] != '\0')
    {
        snprintf(out, len, "%s", declared);
        return;
    }

    if (user_name_by_fd(fd, acct, sizeof(acct)) && acct[0] != '\0')
    {
        snprintf(out, len, "%s", acct);
        return;
    }

    snprintf(out, len, "user%d", fd);
}

// 显示名 → fd，给 to:laoli:你好 这种按名字私聊用
int conn_fd_by_display_name(const char *name)
{
    int fd;

    if (name == NULL || name[0] == '\0') return -1;

    fd = conn_fd_by_name(name);              // 表里给的名字（laoli / xiaomei / qqq）
    if (fd >= 0) return fd;

    fd = user_fd_get(name);                  // 登录账号绑定的 fd
    if (fd > 0)  return fd;

    /* "user7" 这种：没名字的陌生人（第 3 个往后），回包上就显示成 user7，
     * 板子照着 [user7] 写 to:user7:内容 也要能找到人 */
    if (strncmp(name, "user", 4) == 0 && name[4] != '\0')
    {
        int n = atoi(name + 4);

        if (n > 3 && conn_has(n)) return n;
    }

    return -1;                               // 不认识/不在线
}

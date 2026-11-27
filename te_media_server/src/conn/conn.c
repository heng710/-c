// conn.c —— 在线连接表 + fd/名字互查
#include "conn.h"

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

// fd → 显示名：先看声明名，再按默认表 4→zhang 5→laoli 6→xiaomei，7 以后 user7…
void conn_display_name(int fd, char *out, size_t len)
{
    char declared[24];

    conn_name_by_fd(fd, declared, sizeof(declared));

    if (declared[0] != '\0')
    {
        snprintf(out, len, "%s", declared);
        return;
    }

    switch (fd)
    {
        case 4:  snprintf(out, len, "zhang");   break;
        case 5:  snprintf(out, len, "laoli");   break;
        case 6:  snprintf(out, len, "xiaomei"); break;
        default: snprintf(out, len, "user%d", fd); break;
    }
}

// 显示名 → fd，给 to:zhang:你好 这种按名字私聊用
int conn_fd_by_display_name(const char *name)
{
    int fd, want;

    if (name == NULL || name[0] == '\0') return -1;

    fd = conn_fd_by_name(name);              // 客户端声明过的名字
    if (fd >= 0) return fd;

    if (strcmp(name, "zhang") == 0)        want = 4;
    else if (strcmp(name, "laoli") == 0)   want = 5;
    else if (strcmp(name, "xiaomei") == 0) want = 6;
    else if (strncmp(name, "user", 4) == 0) want = atoi(name + 4);
    else return -1;

    return conn_has(want) ? want : -1;       // 算出来的 fd 也得在线
}

// user.c —— 账号表（内核链表），登录/注册都走这里
#include "user.h"

// 按账号找节点，没锁：调用前必须已经持锁
static user_t *user_find_locked(const char *name)
{
    user_t *u;

    list_for_each_entry(u, &g_users, node)
    {
        if (strcmp(u->name, name) == 0)
            return u;
    }
    return NULL;
}

// 插到链表尾部，没锁：调用前必须已经持锁
// 返回 1 成功 / 0 重名 / -1 不合法
static int user_insert_locked(const char *name, const char *pwd)
{
    user_t *u;

    if (name[0] == '\0' || pwd[0] == '\0')       return -1;   // 空的不收
    if (strlen(name) >= 32 || strlen(pwd) >= 32) return -1;   // 太长装不下
    if (user_find_locked(name) != NULL)          return 0;    // 重名

    u = calloc(1, sizeof(user_t));
    if (u == NULL) return -1;

    strcpy(u->name, name);
    strcpy(u->pwd,  pwd);
    u->fd = -1;
    list_add_tail(&u->node, &g_users);

    return 1;
}

// 注册：加一个账号（内部加锁）
int user_add(const char *name, const char *pwd)
{
    int ret;

    pthread_mutex_lock(&g_lock);
    ret = user_insert_locked(name, pwd);
    pthread_mutex_unlock(&g_lock);

    return ret;
}

// 登录校验
int user_check(const char *name, const char *pwd)
{
    user_t *u;
    int     ret = 0;

    pthread_mutex_lock(&g_lock);
    u = user_find_locked(name);
    if (u != NULL && strcmp(u->pwd, pwd) == 0)
        ret = 1;
    pthread_mutex_unlock(&g_lock);

    return ret;
}

// 登录成功后把 fd 记到账号上
void user_bind_fd(const char *name, int fd)
{
    user_t *u;

    pthread_mutex_lock(&g_lock);
    u = user_find_locked(name);
    if (u != NULL) u->fd = fd;
    pthread_mutex_unlock(&g_lock);
}

// 账号总数
int user_count(void)
{
    user_t *u;
    int     n = 0;

    pthread_mutex_lock(&g_lock);
    list_for_each_entry(u, &g_users, node) n++;
    pthread_mutex_unlock(&g_lock);

    return n;
}

// 名字 → 当前 fd，-1 表示离线或没这个人
int user_fd_get(const char *name)
{
    user_t *u;
    int     fd = -1;

    pthread_mutex_lock(&g_lock);
    u = user_find_locked(name);
    if (u != NULL && u->fd > 0) fd = u->fd;
    pthread_mutex_unlock(&g_lock);

    return fd;
}

// fd → 名字（老式 JSON 聊天转发时当 from 用）
int user_name_by_fd(int fd, char *out, size_t len)
{
    user_t *u;
    int     found = 0;

    pthread_mutex_lock(&g_lock);
    list_for_each_entry(u, &g_users, node)
    {
        if (u->fd == fd)
        {
            snprintf(out, len, "%s", u->name);
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);

    return found;
}

// 断开时清掉账号上的 fd，否则以后私聊会往死 fd 上发
void user_unbind_fd(int fd)
{
    user_t *u;

    pthread_mutex_lock(&g_lock);
    list_for_each_entry(u, &g_users, node)
    {
        if (u->fd == fd) u->fd = -1;
    }
    pthread_mutex_unlock(&g_lock);
}

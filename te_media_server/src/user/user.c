// user.c —— 账号表（内核链表），登录/注册都走这里
// 账号同时落在 accounts.txt 里：启动时读回来，注册时追加一行，重启不丢
#include "user.h"

/* ================= 账号文件 =================
 * 服务器可能在 te_media_server/ 下跑（./main），也可能在 src/ 下跑，
 * 所以按顺序找一遍，找到哪个就用哪个；都没有就用第一个名字新建。
 */
static const char *g_acc_candidates[] = {
    "accounts.txt",          /* 在 src/ 目录里跑：./accounts.txt */
    "src/accounts.txt",      /* 在 te_media_server/ 里跑：make && ./main */
    "../src/accounts.txt",   /* 在某个子目录里跑 */
    "/root/accounts.txt",    /* 兜底：放在 root 家目录 */
    NULL
};

static char g_acc_path[256] = "";      /* 真正用的路径，第一次找到就记住 */

static const char *acc_path(void)
{
    FILE *fp;
    int   i;

    if (g_acc_path[0] != '\0') return g_acc_path;

    for (i = 0; g_acc_candidates[i] != NULL; i++)
    {
        fp = fopen(g_acc_candidates[i], "r");
        if (fp != NULL)                     /* 文件已存在，就用它 */
        {
            fclose(fp);
            snprintf(g_acc_path, sizeof(g_acc_path), "%s", g_acc_candidates[i]);
            return g_acc_path;
        }
    }

    /* 一个都没有：用第一个名字，后面注册时自动建出来 */
    snprintf(g_acc_path, sizeof(g_acc_path), "%s", g_acc_candidates[0]);
    return g_acc_path;
}

// 追加一行 "名字 密码"，没锁：调用前必须已经持锁
static void acc_append_locked(const char *name, const char *pwd)
{
    FILE *fp = fopen(acc_path(), "a");

    if (fp == NULL)
    {
        perror("[user] 写账号文件失败");
        return;
    }

    fprintf(fp, "%s %s\n", name, pwd);
    fflush(fp);
    fclose(fp);
}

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

// 注册：加一个账号（内部加锁），成功就同步写进 accounts.txt
int user_add(const char *name, const char *pwd)
{
    int ret;

    pthread_mutex_lock(&g_lock);
    ret = user_insert_locked(name, pwd);
    if (ret == 1)
        acc_append_locked(name, pwd);       /* 注册一个就存一个 */
    pthread_mutex_unlock(&g_lock);

    return ret;
}

// 启动时把 accounts.txt 里的账号读进链表（重复的跳过）
void user_load(void)
{
    FILE *fp;
    char  line[128];
    char  name[40];
    char  pwd[40];
    int   n = 0;

    fp = fopen(acc_path(), "r");
    if (fp == NULL)
    {
        printf("[user] 账号文件 %s 还不存在，从空表开始（第一次注册时会自动创建）\n",
               acc_path());
        return;
    }

    while (fgets(line, sizeof(line), fp) != NULL)
    {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        if (sscanf(line, "%39s %39s", name, pwd) != 2)             continue;

        pthread_mutex_lock(&g_lock);
        if (user_insert_locked(name, pwd) == 1) n++;
        pthread_mutex_unlock(&g_lock);
    }

    fclose(fp);
    printf("[user] 从 %s 载入 %d 个账号\n", acc_path(), n);
}

// 内置默认账号 zhang/123：只在内存里有，不写文件（免得每次启动都追加一遍）
void user_seed(void)
{
    pthread_mutex_lock(&g_lock);
    user_insert_locked("zhang", "123");
    pthread_mutex_unlock(&g_lock);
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

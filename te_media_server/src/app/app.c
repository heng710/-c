// app.c —— 全局变量定义 + 初始化 + 几个发送工具
#include "app.h"
#include "../cJSON.h"

// 全局变量在这里定义（别的地方只 extern 引用）
struct list_head g_users;                              // 账号链表
pthread_mutex_t  g_lock = PTHREAD_MUTEX_INITIALIZER;    // 全局锁
int  g_conn[MAX_CONN];                                 // 在线连接 fd
char g_conn_name[MAX_CONN][24];                        // 每条连接的名字
int  g_conn_n = 0;                                     // 在线数

// 启动时初始化：链表清空 + 建默认账号 zhang/123
void app_init(void)
{
    INIT_LIST_HEAD(&g_users);       // 哨兵 next/prev 指向自己，漏了会段错误

    user_t *u = calloc(1, sizeof(user_t));
    strcpy(u->name, "zhang");
    strcpy(u->pwd,  "123");
    u->fd = -1;                     // 还没人登录
    list_add_tail(&u->node, &g_users);
}

// 发一行文本（调用方自己保证 line 以 '\n' 结尾）
void send_line(int fd, const char *line)
{
    send(fd, line, strlen(line), 0);
}

// 发一条 JSON 回包：{"type":ack,"ok":0/1,"msg":msg} + '\n'
void send_reply(int fd, const char *ack, int ok, const char *msg)
{
    cJSON *o = cJSON_CreateObject();
    char  *s;

    cJSON_AddStringToObject(o, "type", ack);
    cJSON_AddNumberToObject(o, "ok",   ok);
    cJSON_AddStringToObject(o, "msg",  msg);

    s = cJSON_PrintUnformatted(o);      // 不能 cJSON_Print：会带缩进换行，破坏"一行一条"
    if (s != NULL)
    {
        send_line(fd, s);
        send(fd, "\n", 1, 0);           // 补帧尾
        free(s);
    }
    cJSON_Delete(o);
}

// 发一条 JSON 聊天：{"type":type,"from":from,"text":text} + '\n'
void send_chat(int fd, const char *type, const char *from, const char *text)
{
    cJSON *o = cJSON_CreateObject();
    char  *s;

    cJSON_AddStringToObject(o, "type", type);
    cJSON_AddStringToObject(o, "from", from);
    cJSON_AddStringToObject(o, "text", text);

    s = cJSON_PrintUnformatted(o);
    if (s != NULL)
    {
        send_line(fd, s);
        send(fd, "\n", 1, 0);
        free(s);
    }
    cJSON_Delete(o);
}

// 广播给"除自己以外"的所有连接（群聊用）
void broadcast_raw(int from_fd, const char *line)
{
    int fds[MAX_CONN];
    int n = 0, i;

    pthread_mutex_lock(&g_lock);        // 锁里只抄 fd，不在锁里 send
    for (i = 0; i < g_conn_n; i++)
        if (g_conn[i] != from_fd) fds[n++] = g_conn[i];
    pthread_mutex_unlock(&g_lock);

    for (i = 0; i < n; i++)
        send_line(fds[i], line);

    printf("广播 来自 fd=%d：%s（发给 %d 个连接）\n", from_fd, line, n);
}

// 发给所有在线连接（含自己），天气推送用
void send_line_all(const char *line)
{
    int fds[MAX_CONN];
    int n = 0, i;

    pthread_mutex_lock(&g_lock);
    for (i = 0; i < g_conn_n; i++)
        fds[n++] = g_conn[i];
    pthread_mutex_unlock(&g_lock);

    for (i = 0; i < n; i++)
        send_line(fds[i], line);
}

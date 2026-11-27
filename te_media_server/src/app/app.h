// app.h —— 公共定义：常量、账号结构、全局变量
// 所有模块都 include 这个头文件
#ifndef APP_H
#define APP_H

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

#include "../kernel_list.h"

#define MAX_CONN 64                 // 最多同时在线多少条连接

// 一个账号：账号名、密码、当前挂在哪条连接上（-1 = 离线）
typedef struct user
{
    char             name[32];
    char             pwd[32];
    int              fd;
    struct list_head node;          // 挂进 g_users 链表用
} user_t;

// 全局变量（都定义在 app.c 里）
extern struct list_head g_users;                   // 账号链表（哨兵）
extern pthread_mutex_t  g_lock;                    // 一把锁，账号表和连接表共用
extern int              g_conn[MAX_CONN];          // 在线连接的 fd
extern char             g_conn_name[MAX_CONN][24]; // 每条连接声明的名字（可为空）
extern int              g_conn_n;                  // g_conn 里装了几个

// 初始化：链表清空 + 塞一个默认账号 zhang/123
void app_init(void);

// 发送工具
void send_line(int fd, const char *line);                           // 发一行文本
void send_reply(int fd, const char *ack, int ok, const char *msg);   // 发一条 JSON 回包
void send_chat(int fd, const char *type, const char *from, const char *text); // 发一条 JSON 聊天
void broadcast_raw(int from_fd, const char *line);  // 广播给"除自己以外"的人
void send_line_all(const char *line);               // 发给所有人（含自己）

#endif

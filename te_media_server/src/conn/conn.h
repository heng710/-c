// conn.h —— 在线连接表：靠 fd + 名字认人
#ifndef CONN_H
#define CONN_H

#include "../app/app.h"

void conn_add(int fd);                                        // 新连接登记
void conn_del(int fd);                                        // 断开时摘掉
void conn_set_name(int fd, const char *name);                 // 客户端声明的名字
void conn_name_by_fd(int fd, char *out, size_t len);          // fd → 声明名
int  conn_fd_by_name(const char *name);                       // 声明名 → fd
int  conn_has(int fd);                                        // 这个 fd 还在线吗
void conn_display_name(int fd, char *out, size_t len);        // fd → 显示名（4→zhang…）
int  conn_fd_by_display_name(const char *name);               // 显示名 → fd

#endif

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
void conn_display_name(int fd, char *out, size_t len);        // fd → 显示名（声明名→登录账号→userN）
int  conn_fd_by_display_name(const char *name);               // 显示名 → fd

/* ---- 按连接顺序发名字（laoli / xiaomei / 陌生人）----
 * 连上（conn_add 内部已自动重排）→ 第一个非开发板 = laoli，第二个 = xiaomei，
 *                                     第三个往后用 userN（客户端归到「陌生人」）
 * 发过 weather → conn_mark_board(fd)：判定成开发板，不占名字位
 * 登录成功     → conn_login(fd)：把账号名接上（qqq 这种）
 * 断开         → conn_del 内部自动让出名字位，后面的人顺延
 */
void conn_login(int fd);
void conn_mark_board(int fd);
int  conn_is_board(int fd);
void conn_clear_name(int fd);
void conn_peer_remove(int fd);

/* 群聊补发标记：这条连接第一次发消息时返回 1，之后都返回 0 */
int  conn_group_backlog_once(int fd);

/* 抄一份在线 fd（最多 max 个），返回条数 */
int  conn_snapshot(int *fds, int max);

#endif

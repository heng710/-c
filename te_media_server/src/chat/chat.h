// chat.h —— 纯文本聊天：to:目标:内容
#ifndef CHAT_H
#define CHAT_H

#include "../app/app.h"

void handle_plain_chat(int fd, const char *line);

/* ===== 离线消息 =====
 * 私聊对方不在线时，把这条按"收信人名字"存进服务器内存的信箱；
 * 对方下次登录成功那一刻，offline_flush() 按顺序补发给他。
 * 只在内存里，服务器重启就清空。 */
void offline_push(const char *to, const char *from, const char *content);
void offline_flush(int fd, const char *name);

/* 最近 32 条群聊，给"刚连进来、没账号"的人（nc 那种）补看 */
void chat_group_backlog(int fd);

/* 后台补发线程：谁一上线就把他的离线消息/群聊补过去（main 里调一次） */
void chat_offline_worker_start(void);

#endif

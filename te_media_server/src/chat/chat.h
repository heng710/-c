// chat.h —— 纯文本聊天：to:目标:内容
#ifndef CHAT_H
#define CHAT_H

#include "../app/app.h"

void handle_plain_chat(int fd, const char *line);

#endif

// protocol.h —— 处理客户端发来的一整行（JSON 或纯文本）
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include "../app/app.h"

void handle_line(int fd, const char *line);

#endif

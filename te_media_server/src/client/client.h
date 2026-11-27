// client.h —— 一个客户端一个线程
#ifndef CLIENT_H
#define CLIENT_H

#include "../app/app.h"

void *client_routine(void *arg);

#endif

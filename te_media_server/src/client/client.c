// client.c —— 收数据 → 按 '\n' 切包 → 交给 handle_line
// 注意两个坑：1) fd 要按值传进来；2) TCP 会粘包/半包，必须自己攒缓冲
#include "client.h"
#include "../conn/conn.h"
#include "../user/user.h"
#include "../protocol/protocol.h"
#include <stdint.h>
#include <unistd.h>

void *client_routine(void *arg)
{
    int    cf  = (int)(intptr_t)arg;   // 把当初塞进来的 fd 取回来
    char   rx[2048];                   // 累积缓冲
    size_t used = 0;

    printf("客户端 fd=%d 进入线程\n", cf);
    conn_add(cf);                      // 登记进在线连接表

    {   // 先告诉客户端"你是几号"：板子靠这个认出自己发的消息
        char hello[32];
        snprintf(hello, sizeof(hello), "#%d\n", cf);
        send_line(cf, hello);
    }

    while (1)
    {
        char buf[512];
        int  n = recv(cf, buf, sizeof(buf), 0);

        if (n == 0)
        {
            printf("客户端 fd=%d 主动断开\n", cf);
            break;
        }
        if (n < 0)
        {
            perror("recv");     // 必须 break，否则 while 空转烧 CPU
            break;
        }

        if (used + (size_t)n > sizeof(rx))   // 缓冲满就丢旧数据，防越界
            used = 0;

        memcpy(rx + used, buf, (size_t)n);
        used += (size_t)n;

        char *line = rx;
        while (1)
        {
            char *nl = memchr(line, '\n', used - (size_t)(line - rx));
            if (nl == NULL) break;          // 没有 '\n'，剩下的留到下次

            *nl = '\0';

            if (nl > line)                  // 空行跳过
            {
                char *cr = strchr(line, '\r');   // telnet 会带 \r
                if (cr != NULL) *cr = '\0';

                if (line[0] != '\0')
                {
                    printf("收到[%d]: %s\n", cf, line);
                    handle_line(cf, line);
                }
            }
            line = nl + 1;
        }

        // 残余（半条消息）搬回开头，下次 recv 接上；区域重叠必须 memmove
        used -= (size_t)(line - rx);
        memmove(rx, line, used);
    }

    user_unbind_fd(cf);     // 清账号上的 fd
    conn_del(cf);           // 从在线表摘掉
    close(cf);              // 还 fd
    return NULL;
}

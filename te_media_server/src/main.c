// main.c —— 只干两件事：初始化，然后不停 accept
// 其它事情都在各自的文件夹里：app/ 公共、user/ 账号、conn/ 连接表、
// chat/ 聊天、protocol/ 协议分发、client/ 客户端线程、weather/ 天气

#include "app/app.h"            // 全局变量、user_t、app_init
#include "client/client.h"      // client_routine
#include "weather/weather.h"    // 天气模块
#include "chat/chat.h"          // 离线消息补发线程

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <stdint.h>

int main(void)
{
    // 1. 初始化：账号链表 + 默认账号 zhang/123
    app_init();

    // 2. 建 socket
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);

    struct sockaddr_in addr;
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(12345);
    addr.sin_addr.s_addr = inet_addr("192.168.171.8");

    // 3. 端口复用：程序刚退出马上重跑不会 "Address already in use"
    int opt = 1;
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    // 4. 绑定地址+端口
    if (bind(sockfd, (struct sockaddr *)&addr, sizeof(addr)) == -1)
    {
        perror("bind");
        return -1;
    }
    printf("bind success\n");

    // 5. 开始监听
    listen(sockfd, 128);
    printf("服务器监听地址 %s %d\n", inet_ntoa(addr.sin_addr), ntohs(addr.sin_port));
    printf("服务器已启动，等待客户端连接...\n");

    // 6. 天气模块：把"发给所有人"的回调交给它，再起后台线程
    weather_set_push_cb(send_line_all);
    weather_start();

    // 6.5 离线消息补发：谁一上线（名字稳定下来）就把存给他的消息推过去
    chat_offline_worker_start();

    // 7. 一直接客，每个客户端一个线程
    while (1)
    {
        struct sockaddr_in cli;
        socklen_t          len = sizeof(cli);

        int cfd = accept(sockfd, (struct sockaddr *)&cli, &len);
        if (cfd < 0)
        {
            perror("accept");
            continue;
        }

        printf("新客户端 fd=%d ip=%s port=%d\n",
               cfd, inet_ntoa(cli.sin_addr), ntohs(cli.sin_port));

        pthread_t tid;
        pthread_create(&tid, NULL, client_routine, (void *)(intptr_t)cfd);
        pthread_detach(tid);        // 分离：线程结束自动回收，不用 join
    }

    return 0;
}

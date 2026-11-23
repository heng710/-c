#include <stdio.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <pthread.h>



void *thread_function(void *arg){
    int new_sockfd = *(int *)arg;
    while(1){
         char buf[1024];
        bzero(buf, sizeof(buf));
        // 接受客户端发送的数据
        int len = recv(new_sockfd, buf, sizeof(buf), 0);
        if (len == 0)
        {
            printf("客户端退出\n");
            break;
        }
        else if (len == -1)
        {
            perror("recv");
            break;
        }
        else
        {
            printf("客户端%d发送的数据是=%s\n", new_sockfd, buf);
        }
    }
    close(new_sockfd);
    pthread_exit(NULL);
}

int main(int argc, char *argv[])
{
    int sockfd;
    sockfd = socket(PF_INET, SOCK_STREAM, 0);

    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(12345);
    server_addr.sin_addr.s_addr = inet_addr("192.168.171.8");

    bind(sockfd, (struct sockaddr *)&server_addr, sizeof(server_addr));

    struct sockaddr_in new_server_addr;
    socklen_t new_server_addr_len = sizeof(new_server_addr);

    // 监听
    listen(sockfd, 100);

    while (1)
    {
        int new_sockfd;
        new_sockfd = accept(sockfd, (struct sockaddr *)&new_server_addr, &new_server_addr_len);
        printf("连接的客户端的fd是=%d\n", new_sockfd);
        printf("连接的客户端的ip是=%s\n", inet_ntoa(new_server_addr.sin_addr));

       
        pthread_t thread_id;
        int ret = pthread_create(&thread_id, NULL, thread_function, &new_sockfd);
        if(ret!=0){
            perror("pthread_create");
            break;
        }
    }
    // pthread_join(thread_id,NULL);
    // printf("线程结束\n");
    close(sockfd);
    return 0;
}

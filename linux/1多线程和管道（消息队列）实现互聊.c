#include<stdio.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <strings.h>
#include <string.h>
#include<pthread.h>

struct msgbuf {
    long mtype;
    char mtext[1024];
};

void *thread_function(void *arg) {
    int msgid = *(int *)arg;
    while (1) {
        struct msgbuf buf;
        bzero(&buf, sizeof(buf));
        msgrcv(msgid, &buf, sizeof(buf.mtext), 100, 0);
        printf("\n【收到消息】%s\n", buf.mtext);
        if(strcmp(buf.mtext,"exit") ==0 )
        {
            printf("对方退出!\n");
            pthread_exit(NULL);
        }
        printf("请输入> ");
        fflush(stdout);
    }
}

int main(int argc, char *argv[]) {
    key_t key = ftok(".", 10);
    int msgid = msgget(key, 0666 | IPC_CREAT);
    if (msgid == -1) {
        perror("msgget");
        return -1;
    }
    pthread_t thread_id;
    int ret = pthread_create(&thread_id, NULL, thread_function, &msgid);
    if (ret != 0) {
        perror("pthread_create");
        return -1;
    }

    while (1) {
        struct msgbuf buf;
        bzero(&buf, sizeof(buf));
        printf("请输入> ");
        scanf("%s", buf.mtext);
        buf.mtype = 200;
        //修复：发送有效字符+结束符
        msgsnd(msgid, &buf, strlen(buf.mtext)+1, 0);
        if (strcmp(buf.mtext, "exit") == 0)
            exit(0);
    }
    printf("主进程end\n");
    // 注释掉！不要在这里删除队列！
    //msgctl(msgid, IPC_RMID, NULL);
    pthread_join(thread_id,NULL);
    return 0;
}

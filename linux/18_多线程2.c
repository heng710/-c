#include<stdio.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <strings.h>
#include <string.h>
#include<pthread.h>
struct msgbuf{
        long mtype;       //消息的类型，必须大于0
        char mtext[1024];    //正文
};

//线程例程，创建一条线程之后，去执行这个函数
void* start_routine(void *arg)
{
    int msgid = *(int*)arg;
    
    while(1)
    {
        //接收数据 
        struct msgbuf buf;
        bzero(&buf,sizeof(struct msgbuf));
        
        msgrcv(msgid,&buf,sizeof(buf.mtext),100,0);        
        printf("buf:%s\n",buf.mtext);
    }    
} 
int main()
{
    //1、申请key值
    key_t key = ftok(".",10);
    
    //2、根据key值 获取对应的ID号
    int msgid = msgget(key,IPC_CREAT|0666);
    if(msgid == -1)
    {
        printf("msgget error\n");
        return -1;
    }
    
    //创建一条线程
    pthread_t thread;
    pthread_create(&thread,NULL,start_routine,&msgid);
    
    //发送数据
    while(1)
    {
        struct msgbuf buf;
        bzero(&buf,sizeof(struct msgbuf));
        //printf("请输入发送的数据:");
        scanf("%s",buf.mtext);
        buf.mtype = 200;
        
        msgsnd(msgid,&buf,strlen(buf.mtext),0); 
    }
            
    //删除消息队列
    msgctl(msgid,IPC_RMID,NULL);
    
    return 0;
}
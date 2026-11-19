#include<stdio.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <strings.h>
#include <string.h>
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>

struct msgbuf{
        long mtype;       //消息的类型，必须大于0
        char mtext[1024];    //正文
};

void signalHandle(int arg)
{
	exit(0);
}

int main()
{
    	signal(SIGUSR2,signalHandle);
    	
    	//1、申请key值
    	key_t key = ftok(".",10);
    	
    	//2、根据key值 获取对应的ID号
    	int msgid = msgget(key,IPC_CREAT|0666);
    	if(msgid == -1)
    	{
    		printf("msgget error\n");
    		return -1;
    	}
    	//创建一个子进程
    	pid_t id = fork();
    	if(id == -1)
    	{
    		printf("fork error\n");
    		return -1;
    	}
    	else if(id >0)//父进程
    	{
    		while(1)
    		{
    			//发送数据 
    			struct msgbuf buf;
    			bzero(&buf,sizeof(struct msgbuf));
    			//printf("请输入发送的数据:");
    			scanf("%s",buf.mtext);
    			buf.mtype = 100;
    			
    			msgsnd(msgid,&buf,strlen(buf.mtext),0);
    			
    			if(strcmp(buf.mtext,"exit") == 0)
    			{
    				kill(id,SIGUSR2);
    				break;
    			}
    				
    		}
    	}
    	else if(id == 0)//子进程
    	{
    		while(1)
    		{
    			//接收数据 
    			struct msgbuf buf;
    			bzero(&buf,sizeof(struct msgbuf));
    			
    			msgrcv(msgid,&buf,sizeof(buf.mtext),1000,0);
    			
    			printf("recv:%s\n",buf.mtext);
    			
    			if(strcmp(buf.mtext,"exit") == 0)
    			{
    				//删除消息队列
    				msgctl(msgid,IPC_RMID,NULL);
    				
    				kill(getppid(),SIGUSR2);
    				break;
    			}
    		}
    	}
    	
    	wait(NULL);
    	
    	return 0;
}
#include<stdio.h>
#include<stdbool.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <stdlib.h>

int main()
{
    pid_t id = fork();
    if(id >0)/
    {
        printf("parent:%d\n",getpid());
    }
    else if(id ==0)//子进程
    {
        printf("子进程 id:%d 正在运行....\n",getpid());
        pause();//阻塞等待一个信号的到来
       //exit(15);
    }
    //等待子进程退出,并且获取子进程的状态值
    int status;
    waitpid(0,&status,WUNTRACED);
    
    //如果子进程正常退出，则该宏为真。
    if(WIFEXITED(status)){
        //如果子进程正常退出，则该宏将获取子进程的退出值。
        printf("status:%hhu\n",WEXITSTATUS(status) );
    }
    //如果子进程被信号SIGSTOP暂停，且 option 中 WUNTRACED 已经被设置时，则该宏为真。
    if(WIFSTOPPED(status)){
        //如果 WIFSTOPPED(status)为真，则该宏将获取导致子进程暂停的信号值。
         printf("status:%hhu\n",WSTOPSIG(status));
    }
}
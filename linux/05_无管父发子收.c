#include<stdio.h>
#include <unistd.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>


int main()
{
    int fd[2];
    //创建一个无名管道文件 ,创建成功之后 fd[0] 读端  fd[1] 写端
    pipe(fd); //注意，不可以使用open打开无名管道，因为它没有名字，创建的时候默认已经打开了
    
    //创建一个子进程 ，实现父进程与子进程的通信
    pid_t id = fork();
    if(id == -1)//出错
    {
        printf("fork error\n");
        return -1;
    }
    else if(id >0)//父进程
    {
        //给子进程发送数据,也就是说将数据写入 fd[1] 管道中
        while(1)
        {
            printf("[%d]父进程 给子进程发送数据:",getpid());           
            char sendbuf[1024] ={0};
            scanf("%s",sendbuf);
            write(fd[1],sendbuf,strlen(sendbuf));
            if(strcmp(sendbuf,"exit") == 0){                
                break;
            }
                            
        }
         usleep(1000);//稍微延时，等待子进程接收数据  
    }
    else if(id == 0)//子进程
    {
        //sleep(1);
        //接收父进程的信息，也就是说从 读端 管道中 读取数据 fd[0]
        
        while(1)
        {
            char recvbuf[1024]={0};
            read(fd[0],recvbuf,sizeof(recvbuf));        
            printf("[%d]子进程 接收父进程数据:%s\n",getpid(),recvbuf);    

            if(strcmp(recvbuf,"exit") == 0){                
                break;
            }           
        }

        exit(3);    
    }
    
    int status;
    //阻塞等待子进程的退出
    waitpid(-1,&status,WCONTINUED);
    if(WIFEXITED(status)){ //正常退出
        printf("status:%d\n",WEXITSTATUS(status)); //打印退出值
    }

    return 0;
}
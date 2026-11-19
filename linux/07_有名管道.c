#include<stdio.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <string.h>
#include <sys/types.h>
#include <signal.h>
#include <sys/wait.h>

#define  fifo1  "/home/fifo1"
#define  fifo2  "/home/fifo2"

int writeDataToFifo(int childId)
{
    //1、打开有名管道文件
    int fd = open(fifo1,O_RDWR);
    if(fd == -1)
    {
        perror("open fifo error1");
        return -1;
    }
    //2、写入数据 
    while(1)
    {
        char sendbuf[1024]={0};
        scanf("%s",sendbuf);        
        int ret = write(fd,sendbuf,strlen(sendbuf));
        printf("write ret:%d\n",ret);
        if(strcmp(sendbuf,"byebye") == 0){
            //退出之前，给子进程发送致命信号
            kill(childId,SIGKILL);
            break;  
        }               
    }
    //3、关闭文件
    close(fd);
}

int readDataToFifo()
{
    //1、打开有名管道文件
    int fd = open(fifo2,O_RDWR);
    if(fd == -1)
    {
        perror("open fifo error2");
        return -1;
    }
    //2、读取数据 
    while(1)
    {
        char recvbuf[1024]={0}; 
        read(fd,recvbuf,sizeof(recvbuf));
        
        if(strcmp(recvbuf,"byebye") == 0){
            //退出之前，给父进程发送致命信号
            kill(getppid(),SIGKILL);
            break;
        }
            
        printf("recvbuf:%s\n",recvbuf);     
    }

    //3、关闭文件
    close(fd);
}
int main()
{
    //先判断文件是否存在，如果存在则不用创建了
    if(access(fifo1, F_OK) == -1)//access 判断文件是否存在，如果不存在则返回 -1
    {       
        if(mkfifo(fifo1,0777) == -1)//创建一个有名管道文件  
        {
            perror("mkfifo error");
            return -1;
        }   
    }
    //先判断文件是否存在，如果存在则不用创建了
    if(access(fifo2, F_OK) == -1)//access 判断文件是否存在，如果不存在则返回 -1
    {       
        if(mkfifo(fifo2,0777) == -1)//创建一个有名管道文件  
        {
            perror("mkfifo error");
            return -1;
        }   
    }


    pid_t id = fork();
    if(id >0)//父进程
    {
        writeDataToFifo(id);
    }else if(id == 0)//子进程
    {
        readDataToFifo();
    }
    
    wait(NULL);
    
    return 0;
}
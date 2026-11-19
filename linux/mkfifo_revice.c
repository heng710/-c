#include<stdio.h>
#include<unistd.h>
#include<stdlib.h>
#include<sys/types.h>
#include<sys/stat.h>
#include<fcntl.h>
#include<string.h>
#include<sys/wait.h>
#include<time.h>


#define ATFO "/home/fifo"

int main(){
    if(access(ATFO,F_OK)==-1){
        if(mkfifo(ATFO,0777)==-1){
            printf("mkfifo error\n");
        }   
    }
    else{
        printf("mkfifo success\n");
    }
    int fd = open(ATFO,O_RDONLY);
    if(fd==-1){
        perror("open");
        exit(1);
    }
    while(1){
        char buf[1024] = {0};
        read(fd,buf,sizeof(buf));
        printf("接收消息:%s\n",buf);
        if(strcmp(buf,"exit")==0){
            break;
        }
    }
    close(fd);
    return 0;
}
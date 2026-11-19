#include<stdio.h>
#include<unistd.h>
#include<stdlib.h>
#include<sys/types.h>
#include<sys/stat.h>
#include<fcntl.h>
#include<string.h>
#include<sys/wait.h>



int main(){
    int fd[2];
    int ret=pipe(fd);
    


    pid_t pid=fork();
    if(pid==-1){
        perror("fork");
        exit(1);
    }
    else if(pid>0)
    {
        printf("parent:%d\n",getpid());
        char buf[1024]={0};
        scanf("%s",buf);
        write(fd[1],buf,strlen(buf));
    }
    else if(pid==0){
        sleep(1);
        char buf[1024]={0};
        read(fd[0],buf,sizeof(buf));
        printf("child:%d\n",getpid());
        printf("parent:%s\n",buf);
    }
    int status;
    waitpid(-1,&status,WCONTINUED);

    return 0;
}

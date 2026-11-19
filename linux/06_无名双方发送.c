#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>
#include <string.h>

int main(void)
{
    int p1[2]; //父→子
    int p2[2]; //子→父
    pipe(p1);
    pipe(p2);

    pid_t pid = fork();
    if(pid == 0)
    {
        //子进程：读p1，写p2
        close(p1[1]);
        close(p2[0]);

        char buf[128];
        read(p1[0], buf, sizeof(buf));
        printf("子收到：%s\n", buf);

        write(p2[1], "child reply", strlen("child reply")+1);
        close(p1[0]);
        close(p2[1]);
        return 123;
    }
    else
    {
        //父进程：写p1，读p2
        close(p1[0]);
        close(p2[1]);

        write(p1[1], "parent send", strlen("parent send")+1);

        char buf[128];
        read(p2[0], buf, sizeof(buf));
        printf("父收到：%s\n", buf);

        close(p1[1]);
        close(p2[0]);

        //你原来的waitpid代码，保留WCONTINUED
        int status;
        waitpid(-1, &status, WCONTINUED);
        if(WIFEXITED(status))
        {
            printf("子正常退出,exit=%d\n", WEXITSTATUS(status));
        }
        else if(WIFCONTINUED(status))
        {
            printf("子被SIGCONT恢复运行\n");
        }
    }
    return 0;
}

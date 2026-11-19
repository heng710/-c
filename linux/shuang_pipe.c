#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>

int main()
{
    int fd[2];
    pipe(fd);

    int cnt = 0;
    pid_t pid = fork();
    if (pid == -1)
    {
        perror("fork");
        exit(1);
    }
    else if (pid > 0)
    {
        while (1)
        {
            printf("parent:%d\n", getpid());
            char buf[1024] = {0};
            sprintf(buf, "hello %d", cnt);
            write(fd[1], buf, strlen(buf));
            if (strcmp(buf, "exit") == 0)
            {
                break;
            }
            cnt++;
            sleep(5);
        }
        usleep(1000);
    }
    else if (pid == 0)
    {
        sleep(1);
        while (1)
        {
            char buf[1024] = {0};
            read(fd[0], buf, sizeof(buf));
            printf("child:%d\n", getpid());
            printf("接收父进程消息:%s\n", buf);
            if (strcmp(buf, "exit") == 0)
            {
                break;
            }
        }
        exit(3);
    }
    int status;
    waitpid(-1, &status, WCONTINUED);
    if (WIFEXITED(status))
    {
        printf("exit:%d\n", WEXITSTATUS(status));
    }
    printf("--------------------------------\n");
    return 0;
}
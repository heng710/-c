#include<stdio.h>
#include<time.h>
#include<stdbool.h>
#include <unistd.h>
#include<stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>


int  main()
{
	int i = 0;
	int ret = 0;
	pid_t pid;
	
	for(i=0;i<4;i++)
	{
		pid = fork();
		if(pid > 0)//父进程 
		{
			wait(NULL);
			printf("parent:%d\n",getpid());
			break;
		}
		else if(pid == 0)//子进程
		{			
			printf("child:%d\n",getpid());
		}
	}
}
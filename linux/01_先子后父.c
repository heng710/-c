#include<stdio.h>
#include<time.h>
#include<stdbool.h>
#include <unistd.h>
#include<stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>


int  main()
{		
	/*优化*/
	int i = 0;
	int ret = 0;
	pid_t id;
	
	for(i = 0; i<4;i++)
	{
		if((id = fork())== 0)
		{
			break;
		}
	}

	if(id == 0)//子进程
	{
		printf("child%d:%d\n",i,getpid());
		exit(1);
	}	
	
	if(id > 0)//父进程
	{
		sleep(1);
		for(int k=0; k<4; k++){
			printf("回收子进程:%d\n",wait(NULL));
		}		
	}
	
	printf("parent:%d\n",getpid());
}
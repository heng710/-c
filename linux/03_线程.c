#include<stdio.h>
#include<pthread.h>
#include<unistd.h>

int pthread_status = 10;//退出值

//线程例程，创建一条线程之后，去执行这个函数
void* start_routine(void *arg)
{
    int count=0;
    
    while(1)
    {
        sleep(1);
        printf("start_routine:%lu\n",pthread_self()); //pthread_self 打印自己的线程ID号

        if(count++ == 4)
        {
            break;
        }
    }
    //子线程主动退出
    pthread_exit(&pthread_status);
    
    printf("end\n");
    
    //return &pthread_status;
} 

int main()
{
    //创建一条子线程
    pthread_t thread;
    pthread_create(&thread,NULL,start_routine,NULL);
    
    //sleep(1);
    printf("main\n");
    
    //等待子线程退出
    void *p = NULL;
    pthread_join(thread,&p); // p = (void*)&pthread_status
    
    printf("thread:%lu retval:%d pthread_status:%d\n",thread,*(int*)p,pthread_status);
    
    return 0;
}
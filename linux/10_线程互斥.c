#include <stdio.h>
#include <fcntl.h>
#include <sys/types.h>
#include <semaphore.h>
#include <string.h>
#include<pthread.h>
#include <unistd.h>

int g_val = 0;
sem_t *sem;
//线程例程，创建一条线程之后，去执行这个函数
void* start_routine1(void *arg)
{
    printf("start_routine1 start\n");
    sem_wait(sem);
    g_val = 100;
    sleep(2);//延时2秒，此时 线程2 执行 g_val = 200;  该变量的值已经被线程2改变了
    
    printf("start_routine1 g_val:%d\n",g_val);
    sem_post(sem);
    pthread_exit(NULL);
} 
//线程例程，创建一条线程之后，去执行这个函数
void* start_routine2(void *arg)
{
    
    sleep(1);//延时1秒，此时 线程1 执行 g_val = 100;
   sem_wait(sem);
    g_val = 200;

    printf("start_routine2 g_val:%d\n",g_val);
    sem_post(sem);
    pthread_exit(NULL);
} 
int main()
{
    sem_unlink("/namesem");
    sem=sem_open("/namesem",O_CREAT,0666,1);
    if(sem == SEM_FAILED){
        perror("sem_open error");
        return -1;
    }
    printf("%p\n",sem);
       //创建一条子线程
    pthread_t thread1;
    pthread_create(&thread1,NULL,start_routine1,NULL);
    //创建一条子线程
    pthread_t thread2;
    pthread_create(&thread2,NULL,start_routine2,NULL);
    
    
    //等待子线程退出
    pthread_join(thread1,NULL); 
    pthread_join(thread2,NULL);
    
    return 0;
}
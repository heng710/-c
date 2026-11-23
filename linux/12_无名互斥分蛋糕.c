#include <stdio.h>
#include <pthread.h>

#define N 5
int array[N][N] = {
    {10,20,30,40,50},
    {11,22,33,44,55},
    {66,77,88,99,11},
    {12,31,12,34,45},
    {12,43,45,66,77}
};

int total = 0;               //全局累加总和
pthread_mutex_t mutex;       //互斥锁

//线程回调函数：参数是当前要计算的行号
void *row_sum(void *arg)
{
    int row = *(int *)arg;
    int sum = 0;
    //先算本行的和（读数组，不需要锁）
    for(int i = 0; i < N; i++)
    {
        sum += array[row][i];
    }
    printf("第%d行 和 = %d\n", row, sum);

    //修改全局total，加锁保护
    pthread_mutex_lock(&mutex);
    total += sum;
    pthread_mutex_unlock(&mutex);

    pthread_exit(NULL);
}

int main(void)
{
    pthread_t tid[N];
    int row_id[N];   //存每行编号，传给线程

    pthread_mutex_init(&mutex, NULL);

    for(int i = 0; i < N; i++)
    {
        row_id[i] = i;
        pthread_create(&tid[i], NULL, row_sum, &row_id[i]);
    }

    //等待所有线程全部执行完毕
    for(int i = 0; i < N; i++)
    {
        pthread_join(tid[i], NULL);
    }

    printf("矩阵全部元素总和 total = %d\n", total);

    pthread_mutex_destroy(&mutex);
    return 0;
}

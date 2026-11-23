#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <curl/curl.h>
#include <stddef.h>
#include <unistd.h>   // unlink 删文件用
#include "cJSON.h"


typedef struct {
    char *buffer;
    size_t buf_len;
}RespData;

static size_t write_callback(void *contents, size_t size, size_t nmemb, void *user_arg)
{
    size_t real_size = size * nmemb;
    RespData *resp = (RespData *)user_arg;

    char *new_buf = realloc(resp->buffer, resp->buf_len + real_size + 1);
    if(new_buf == NULL)
    {
        printf("内存分配失败\n");
        return 0;
    }
    resp->buffer = new_buf;
    memcpy(resp->buffer + resp->buf_len, contents, real_size);
    resp->buf_len += real_size;
    resp->buffer[resp->buf_len] = '\0';

    return real_size;
}

int get_api_data(const char *url, char *out, int out_max_len)
{
    CURL *curl = curl_easy_init();
    if(curl == NULL)
    {
        printf("curl初始化失败\n");
        return -1;
    }
    RespData resp;
    resp.buffer = NULL;
    resp.buf_len = 0;

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);

    CURLcode ret = curl_easy_perform(curl);
    if(ret == CURLE_OK && resp.buffer != NULL)
    {
        snprintf(out, out_max_len, "%s", resp.buffer);
    }
    free(resp.buffer);
    curl_easy_cleanup(curl);

    if(ret == CURLE_OK)
        return 0;
    else
        return -1;
}

int main(void)
{
    const char *api_url = "https://apis.juhe.cn/simpleWeather/query?key=c403c6c3dc1a3c0a6a459cf91d3e024d&city=%E9%82%AF%E9%83%B8&future_num=2";
    char json_buf[2048] = {0};

    printf("正在请求API...\n");
    if(get_api_data(api_url, json_buf, sizeof(json_buf)) != 0)
    {
        printf("API请求失败！检查网络、url\n");
        return -1;
    }

    // ========== 每次先删除旧文件 ==========
    unlink("json.json");

    // ========== 写入新文件 ==========
    FILE *fp = fopen("json.json", "w");
    if(fp == NULL)
    {
        printf("创建json.txt失败\n");
        return -1;
    }
    fputs(json_buf, fp);
    fclose(fp);

    printf("✅ 数据已经写入当前目录 json.json\n");
    
    FILE *fp_read = fopen("json.json", "r");
    if(fp_read == NULL)
    {
        printf("打开json.json失败\n");
        return -1;
    }
    char buf[2048] = {0};
    fread(buf, sizeof(buf), 1, fp_read);
    cJSON *test = cJSON_Parse(buf);
   
    cJSON *result=cJSON_GetObjectItem(test,"result");
    cJSON *city=cJSON_GetObjectItem(result,"city");

    printf("city:%s\n",city->valuestring);
    cJSON *realtime=cJSON_GetObjectItem(result,"realtime");
    cJSON *info=cJSON_GetObjectItem(realtime,"info");
    printf("info:%s\n",info->valuestring);
  







    fclose(fp_read);

    return 0;
}

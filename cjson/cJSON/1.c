#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <curl/curl.h>
#include <stddef.h>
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
        printf("API请求失败!检查网络、url\n");
        return -1;
    }
    printf("拿到原始json字符串:\n%s\n\n", json_buf);

    cJSON *root = cJSON_Parse(json_buf);
    if(root == NULL)
    {
        printf("JSON解析失败\n");
        return -1;
    }

    cJSON *reason_item = cJSON_GetObjectItem(root, "reason");
    cJSON *err_item = cJSON_GetObjectItem(root, "error_code");

    if(reason_item != NULL && reason_item->type == cJSON_String)
    {
        printf("返回说明：%s\n", reason_item->valuestring);
    }
    if(err_item != NULL && err_item->type == cJSON_Number)
    {
        printf("错误码：%.0f\n", err_item->valuedouble);
    }

    cJSON *result_item = cJSON_GetObjectItem(root, "result");
    if(result_item != NULL && result_item->type == cJSON_Object)
    {
        cJSON *city_item = cJSON_GetObjectItem(result_item, "city");
        if(city_item != NULL && city_item->type == cJSON_String)
        {
            printf("城市：%s\n", city_item->valuestring);
        }

        cJSON *realtime_item = cJSON_GetObjectItem(result_item, "realtime");
        if(realtime_item != NULL && realtime_item->type == cJSON_Object)
        {
            cJSON *temp = cJSON_GetObjectItem(realtime_item, "temperature");
            cJSON *info = cJSON_GetObjectItem(realtime_item, "info");
            cJSON *wind = cJSON_GetObjectItem(realtime_item, "direct");
            cJSON *power = cJSON_GetObjectItem(realtime_item, "power");
            cJSON *hum = cJSON_GetObjectItem(realtime_item, "humidity");

            if(temp != NULL && temp->type == cJSON_String)
                printf("温度：%s ℃\n", temp->valuestring);
            if(info != NULL && info->type == cJSON_String)
                printf("天气：%s\n", info->valuestring);
            if(wind != NULL && wind->type == cJSON_String)
                printf("风向：%s\n", wind->valuestring);
            if(power != NULL && power->type == cJSON_String)
                printf("风力：%s\n", power->valuestring);
            if(hum != NULL && hum->type == cJSON_String)
                printf("湿度：%s%%\n", hum->valuestring);
        }
    }

    cJSON_Delete(root);
    return 0;
}


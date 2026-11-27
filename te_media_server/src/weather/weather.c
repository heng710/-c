/* =========================================================================
 * weather.c —— 服务器端天气抓取模块
 *
 * 做的事很简单，三步：
 *   1. libcurl 走 HTTPS 把聚合数据的 JSON 拉回来
 *   2. cJSON 解析成 weather_t（只留板子上要显示的那几个字段）
 *   3. 存进全局缓存；内容变了就给所有在线客户端推一行 @weather|...
 *
 * 注意：服务器里的 cJSON 是 2009 年的老版本，
 *       没有 cJSON_GetObjectItemCaseSensitive / cJSON_IsString，
 *       所以只能用 cJSON_GetObjectItem + item->type == cJSON_String。
 * ========================================================================= */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>

#include <curl/curl.h>

#include "../cJSON.h"
#include "weather.h"

/* 邯郸的 UTF-8 百分号编码是 %E9%82%AF%E9%83%B8（用户原地址里的 ...8A 是错字，接口会回 207301） */
#define API_URL  "https://apis.juhe.cn/simpleWeather/query?key=c403c6c3dc1a3c0a6a459cf91d3e024d&city=%E9%82%AF%E9%83%B8&future_num=5"

#define FETCH_SEC   7200     /* 每 2 小时抓一次（用户要求），别把接口配额刷爆 */
#define LINE_MAXLEN 256

typedef struct {
    int  valid;              /* 抓到过数据没有 */
    char temp[12];           /* 实况温度   "23"      */
    char hum[12];            /* 湿度       "45" （去了 % ） */
    char power[12];          /* 风力       "2"  （"2级" 里抠数字） */
    char dir[32];            /* 风向       "东北风"   */
    char info[32];           /* 天气       "晴"       */
    char dtemp[3][16];       /* 明天/后天/大后天温度 "9/20" （去了 ℃ ） */
    char dinfo[3][32];       /* 明天/后天/大后天天气 "多云"   */
} weather_t;

static weather_t        g_wt;                                  /* 缓存 */
static pthread_mutex_t  g_wt_lock = PTHREAD_MUTEX_INITIALIZER;  /* 保护 g_wt */
static void           (*g_push)(const char *line) = NULL;       /* 推送回调 */
static char             g_last_line[LINE_MAXLEN];               /* 上次推过的内容，用来判断"变没变" */

void weather_set_push_cb(void (*cb)(const char *line))
{
    g_push = cb;
}

/* ------------------------- 1. HTTPS 抓 body ------------------------- */

typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
} body_t;

static size_t on_write(char *ptr, size_t size, size_t nmemb, void *user)
{
    body_t *b = (body_t *)user;
    size_t  n = size * nmemb;

    if (b->len + n + 1 > b->cap)      /* 预留 1 字节放 '\0'，超了就中止 */
        return 0;

    memcpy(b->buf + b->len, ptr, n);
    b->len += n;
    b->buf[b->len] = '\0';
    return n;
}

/* 返回 0 失败，1 成功（成功时 out 里是 JSON 原文） */
static int http_get(const char *url, char *out, size_t outlen)
{
    CURL    *curl;
    CURLcode res;
    body_t   b;

    b.buf = out;
    b.len = 0;
    b.cap = outlen;
    out[0] = '\0';

    curl = curl_easy_init();
    if (curl == NULL)
        return 0;

    curl_easy_setopt(curl, CURLOPT_URL,            url);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT,        8L);       /* 总超时 8 秒 */
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);       /* 允许 302 跳转 */
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,  on_write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA,      &b);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);        /* 板子/VM 上没装证书链就先关掉校验 */
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT,      "curl/7.68");

    res = curl_easy_perform(curl);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        printf("[天气] curl 失败：%s\n", curl_easy_strerror(res));
        return 0;
    }
    if (b.len == 0) {
        printf("[天气] 空响应\n");
        return 0;
    }
    return 1;
}

/* ------------------------- 2. cJSON 解析 ------------------------- */

/* 取字符串字段，取不到返回空串（老 cJSON 只能这么写） */
static const char *js(cJSON *obj, const char *key)
{
    cJSON *it;

    if (obj == NULL)
        return "";
    it = cJSON_GetObjectItem(obj, key);
    if (it == NULL || it->type != cJSON_String || it->valuestring == NULL)
        return "";
    return it->valuestring;
}

/* 只保留开头的数字 / '-' / '/'，比如 "45%"→"45"、"2级"→"2"、"9/20℃"→"9/20" */
static void keep_num(char *dst, size_t dlen, const char *src)
{
    size_t i = 0;

    if (src == NULL) { dst[0] = '\0'; return; }
    while (src[i] != '\0' && i + 1 < dlen) {
        char c = src[i];
        if ((c >= '0' && c <= '9') || c == '-' || c == '/')
            dst[i] = c;
        else
            break;
        i++;
    }
    dst[i] = '\0';
}

/* 整串拷贝（截断保护） */
static void copy_str(char *dst, size_t dlen, const char *src)
{
    size_t i = 0;

    if (src == NULL) { dst[0] = '\0'; return; }
    while (src[i] != '\0' && i + 1 < dlen) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

/* 返回 1 表示解析成功并填好 w */
static int parse_json(const char *body, weather_t *w)
{
    cJSON *root, *err, *result, *realtime, *future;
    int    i, n;

    root = cJSON_Parse(body);
    if (root == NULL) {
        printf("[天气] JSON 解析失败\n");
        return 0;
    }

    err = cJSON_GetObjectItem(root, "error_code");
    if (err != NULL && err->type == cJSON_Number && err->valueint != 0) {
        printf("[天气] 接口返回错误码 %d：%s\n",
               err->valueint, js(root, "reason"));
        cJSON_Delete(root);
        return 0;
    }

    result = cJSON_GetObjectItem(root, "result");
    if (result == NULL) {
        printf("[天气] 没有 result 字段\n");
        cJSON_Delete(root);
        return 0;
    }

    /* 实况 */
    realtime = cJSON_GetObjectItem(result, "realtime");
    keep_num(w->temp,  sizeof w->temp,  js(realtime, "temperature"));
    keep_num(w->hum,   sizeof w->hum,   js(realtime, "humidity"));
    keep_num(w->power, sizeof w->power, js(realtime, "power"));
    copy_str(w->dir,   sizeof w->dir,   js(realtime, "direct"));
    copy_str(w->info,  sizeof w->info,  js(realtime, "info"));

    /* 预报：future[0] 是今天，取 future[1..3] 当明天/后天/大后天 */
    future = cJSON_GetObjectItem(result, "future");
    n = (future != NULL) ? cJSON_GetArraySize(future) : 0;
    for (i = 0; i < 3; i++) {
        cJSON *day = (n > i + 1) ? cJSON_GetArrayItem(future, i + 1) : NULL;
        keep_num(w->dtemp[i], sizeof w->dtemp[i], js(day, "temperature"));
        copy_str(w->dinfo[i], sizeof w->dinfo[i], js(day, "weather"));
    }

    cJSON_Delete(root);

    if (w->temp[0] == '\0' && w->info[0] == '\0') {
        printf("[天气] 关键字段都是空的，当作失败\n");
        return 0;
    }
    return 1;
}

/* ------------------------- 3. 组包 / 推送 ------------------------- */

static void build_line(const weather_t *w, char *out, size_t outlen)
{
    snprintf(out, outlen,
             "@weather|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s\n",
             w->temp,  w->hum,  w->power,
             w->dir,   w->info,
             w->dtemp[0], w->dtemp[1], w->dtemp[2],
             w->dinfo[0], w->dinfo[1], w->dinfo[2]);
}

/* 抓一次 + 解析 + 更新缓存；有变化就推。返回 1 表示这次抓成功了 */
static int weather_fetch_once(void)
{
    static char body[8192];      /* 静态，别在栈上放大数组 */
    weather_t   w;
    char        line[LINE_MAXLEN];
    int         changed;

    memset(&w, 0, sizeof w);

    if (!http_get(API_URL, body, sizeof body))
        return 0;
    if (!parse_json(body, &w))
        return 0;

    w.valid = 1;
    build_line(&w, line, sizeof line);

    pthread_mutex_lock(&g_wt_lock);
    g_wt = w;
    changed = (strcmp(line, g_last_line) != 0);
    if (changed)
        copy_str(g_last_line, sizeof g_last_line, line);
    pthread_mutex_unlock(&g_wt_lock);

    printf("[天气] %s %s %s级 %s 湿度%s%%  明天%s %s\n",
           w.info, w.temp, w.power, w.dir, w.hum,
           w.dtemp[0], w.dinfo[0]);

    if (changed && g_push != NULL) {
        printf("[天气] 内容有变化，推给所有在线客户端\n");
        g_push(line);
    }
    return 1;
}

static void *weather_thread(void *arg)
{
    (void)arg;

    while (1) {
        weather_fetch_once();     /* 失败也没关系，保留旧缓存 */
        sleep(FETCH_SEC);
    }
    return NULL;
}

void weather_start(void)
{
    pthread_t tid;

    curl_global_init(CURL_GLOBAL_DEFAULT);   /* libcurl 要求先全局初始化一次 */

    if (pthread_create(&tid, NULL, weather_thread, NULL) != 0) {
        printf("[天气] 线程创建失败，天气功能不可用\n");
        return;
    }
    pthread_detach(tid);
    printf("[天气] 后台线程已启动，每 %d 秒刷新一次\n", FETCH_SEC);
}

/* 客户端问天气：立刻回缓存，不等下一次抓取 */
void weather_request(int fd)
{
    char line[LINE_MAXLEN];
    int  ok;

    pthread_mutex_lock(&g_wt_lock);
    ok = g_wt.valid;
    if (ok)
        build_line(&g_wt, line, sizeof line);
    pthread_mutex_unlock(&g_wt_lock);

    if (ok) {
        send(fd, line, strlen(line), 0);
        printf("[天气] 已把缓存发给 fd=%d\n", fd);
    } else {
        /* 还没抓到过，先给一行占位，板子会显示 "--" */
        const char *ph = "@weather|--|--|--|--|--|--|--|--|--|--|--\n";
        send(fd, ph, strlen(ph), 0);
        printf("[天气] 缓存还没好，给 fd=%d 发了占位\n", fd);
    }
}

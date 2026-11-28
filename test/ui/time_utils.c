// time_utils.c —— 取系统时间/日期字符串，给主页和天气页用
#include "time_utils.h"
#include <time.h>
#include <stdio.h>

/* ===== 绑定的 label 指针：谁调用就绑谁，没绑的为 NULL 自动跳过 ===== */
static lv_obj_t *g_lab_hour    = NULL;   /* 登录页 小时 label（ui_Label5） */
static lv_obj_t *g_lab_min     = NULL;   /* 登录页 分钟 label（ui_Label8） */
static lv_obj_t *g_lab_clock   = NULL;   /* 整串 HH:MM:SS label */
static lv_obj_t *g_lab_weather = NULL;   /* 天气页 日期+星期+时分 label */
static lv_obj_t *g_lab_date    = NULL;   /* 天气页 日期 label（ui_date） */
static lv_obj_t *g_lab_week    = NULL;   /* 天气页 星期 label（ui_week，今天） */
static lv_obj_t *g_lab_week2   = NULL;   /* 天气页 明天 label（ui_Label23） */
static lv_obj_t *g_lab_week3   = NULL;   /* 天气页 后天 label（ui_Label26） */
static lv_obj_t *g_lab_week4   = NULL;   /* 天气页 第四天 label（ui_Label27） */
static lv_obj_t *g_lab_hour2   = NULL;   /* 天气页 小时 label（ui_hour） */
static lv_obj_t *g_lab_min2    = NULL;   /* 天气页 分钟 label（ui_men） */

static lv_timer_t *g_time_timer = NULL;  /* 1 秒周期刷新定时器（登录页/天气页共用） */

/* 中文星期表，week: 0=周日 */
static const char *week_str[] = {"周日","周一","周二","周三","周四","周五","周六"};

bool time_get_all(time_info_t *t)
{
    if(t == NULL)
    {
        return false;
    }

    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    if(local == NULL)
    {
        return false;
    }

    t->year  = local->tm_year + 1900;
    t->mon   = local->tm_mon + 1;
    t->day   = local->tm_mday;
    t->week  = local->tm_wday;
    t->hour  = local->tm_hour;
    t->min   = local->tm_min;
    t->sec   = local->tm_sec;
    return true;
}

void time_fmt_hh(char *buf, int buf_len, const time_info_t *t)
{
    if(buf == NULL || buf_len < 3 || t == NULL)
    {
        return;
    }
    snprintf(buf, buf_len, "%02d", t->hour);
}

void time_fmt_mm(char *buf, int buf_len, const time_info_t *t)
{
    if(buf == NULL || buf_len < 3 || t == NULL)
    {
        return;
    }
    snprintf(buf, buf_len, "%02d", t->min);
}

void time_fmt_hhmmss(char *buf, int buf_len, const time_info_t *t)
{
    if(buf == NULL || buf_len < 9 || t == NULL)
    {
        return;
    }
    snprintf(buf, buf_len, "%02d:%02d:%02d", t->hour, t->min, t->sec);
}

void time_fmt_date(char *buf, int buf_len, const time_info_t *t)
{
    if(buf == NULL || buf_len < 12 || t == NULL)
    {
        return;
    }
    snprintf(buf, buf_len, "%04d-%02d-%02d", t->year, t->mon, t->day);
}

void time_fmt_week(char *buf, int buf_len, const time_info_t *t)
{
    if(buf == NULL || buf_len < 8 || t == NULL)
    {
        return;
    }
    snprintf(buf, buf_len, "%s", week_str[t->week]);
}

void time_fmt_full(char *buf, int buf_len, const time_info_t *t)
{
    if(buf == NULL || buf_len < 32 || t == NULL)
    {
        return;
    }
    snprintf(buf, buf_len, "%04d-%02d-%02d %s %02d:%02d",
             t->year, t->mon, t->day, week_str[t->week], t->hour, t->min);
}

/* 取"今天往后第 day_offset 天"的时间（0=今天，1=明天…），跨月跨年由 mktime 自动进位 */
bool time_get_shift(time_info_t *t, int day_offset)
{
    time_t now;
    struct tm base;
    struct tm *lt;

    if(t == NULL)
    {
        return false;
    }

    now = time(NULL);
    lt  = localtime(&now);
    if(lt == NULL)
    {
        return false;
    }

    base = *lt;
    base.tm_mday  += day_offset;   /* 日期直接加，mktime 会把它规范化（如 31 号+1 变下月 1 号） */
    base.tm_hour   = 11;           /* 固定在白天换算，避免夏令时边界把日期算错一天 */
    base.tm_min    = 0;
    base.tm_sec    = 0;
    base.tm_isdst  = -1;

    now = mktime(&base);
    if(now == (time_t)-1)
    {
        return false;
    }

    lt = localtime(&now);
    if(lt == NULL)
    {
        return false;
    }

    t->year = lt->tm_year + 1900;
    t->mon  = lt->tm_mon + 1;
    t->day  = lt->tm_mday;
    t->week = lt->tm_wday;
    t->hour = lt->tm_hour;
    t->min  = lt->tm_min;
    t->sec  = lt->tm_sec;
    return true;
}

void time_fmt_week_offset(char *buf, int buf_len, int day_offset)
{
    time_info_t t;

    if(buf == NULL || buf_len < 8)
    {
        return;
    }
    if(time_get_shift(&t, day_offset) == false)
    {
        return;
    }
    snprintf(buf, buf_len, "%s", week_str[t.week % 7]);
}

void time_fmt_date_offset(char *buf, int buf_len, int day_offset)
{
    time_info_t t;

    if(buf == NULL || buf_len < 12)
    {
        return;
    }
    if(time_get_shift(&t, day_offset) == false)
    {
        return;
    }
    snprintf(buf, buf_len, "%04d-%02d-%02d", t.year, t.mon, t.day);
}

/* 把当前时间刷到所有已绑定的 label（必须在 LVGL 线程内调用，lv_timer 回调刚好满足） */
static void time_update_all(void)
{
    time_info_t t;
    char buf_hour[4];
    char buf_min[4];
    char buf_clock[16];
    char buf_weather[48];
    char buf_date[16];
    char buf_week[16];
    char buf_week2[16];
    char buf_week3[16];
    char buf_week4[16];

    if(time_get_all(&t) == false)
    {
        return;
    }

    time_fmt_hh(buf_hour, sizeof(buf_hour), &t);
    time_fmt_mm(buf_min, sizeof(buf_min), &t);
    time_fmt_hhmmss(buf_clock, sizeof(buf_clock), &t);
    time_fmt_full(buf_weather, sizeof(buf_weather), &t);
    time_fmt_date(buf_date, sizeof(buf_date), &t);
    time_fmt_week(buf_week, sizeof(buf_week), &t);

    /* 明天 / 后天 / 第四天：分别往后推 1、2、3 天，跨月跨年由 mktime 自动进位 */
    time_fmt_week_offset(buf_week2, sizeof(buf_week2), 1);
    time_fmt_week_offset(buf_week3, sizeof(buf_week3), 2);
    time_fmt_week_offset(buf_week4, sizeof(buf_week4), 3);

    if(g_lab_hour != NULL)
    {
        lv_label_set_text(g_lab_hour, buf_hour);
    }
    if(g_lab_min != NULL)
    {
        lv_label_set_text(g_lab_min, buf_min);
    }
    if(g_lab_hour2 != NULL)
    {
        lv_label_set_text(g_lab_hour2, buf_hour);
    }
    if(g_lab_min2 != NULL)
    {
        lv_label_set_text(g_lab_min2, buf_min);
    }
    if(g_lab_clock != NULL)
    {
        lv_label_set_text(g_lab_clock, buf_clock);
    }
    if(g_lab_weather != NULL)
    {
        lv_label_set_text(g_lab_weather, buf_weather);
    }
    if(g_lab_date != NULL)
    {
        lv_label_set_text(g_lab_date, buf_date);
    }
    if(g_lab_week != NULL)
    {
        lv_label_set_text(g_lab_week, buf_week);
    }
    if(g_lab_week2 != NULL)
    {
        lv_label_set_text(g_lab_week2, buf_week2);
    }
    if(g_lab_week3 != NULL)
    {
        lv_label_set_text(g_lab_week3, buf_week3);
    }
    if(g_lab_week4 != NULL)
    {
        lv_label_set_text(g_lab_week4, buf_week4);
    }
}

static void time_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    time_update_all();
}

/* 懒创建：登录页、天气页都调用的话共用同一个定时器，不会重复开 */
static void time_timer_ensure(void)
{
    if(g_time_timer == NULL)
    {
        g_time_timer = lv_timer_create(time_timer_cb, 1000, NULL);
    }
}

void time_start_clock_task(lv_obj_t *label_hour, lv_obj_t *label_min)
{
    g_lab_hour = label_hour;
    g_lab_min  = label_min;

    time_update_all();   /* 先立刻刷一次，避免刚进页面还停在 13:50 */
    time_timer_ensure();
}

/* 天气页的时/分（ui_hour / ui_men），和登录页各自独立，互不抢占 */
void time_start_clock_task2(lv_obj_t *label_hour, lv_obj_t *label_min)
{
    g_lab_hour2 = label_hour;
    g_lab_min2  = label_min;

    time_update_all();
    time_timer_ensure();
}

void time_start_refresh_task(lv_obj_t *label_clock, lv_obj_t *label_weather)
{
    g_lab_clock   = label_clock;
    g_lab_weather = label_weather;

    time_update_all();
    time_timer_ensure();
}

/* 明天（ui_Label23） */
void time_start_date_task2(lv_obj_t *label_week)
{
    g_lab_week2 = label_week;

    time_update_all();
    time_timer_ensure();
}

/* 后天（ui_Label26） */
void time_start_date_task3(lv_obj_t *label_week)
{
    g_lab_week3 = label_week;

    time_update_all();
    time_timer_ensure();
}

/* 大后天（ui_Label27） */
void time_start_date_task4(lv_obj_t *label_week)
{
    g_lab_week4 = label_week;

    time_update_all();
    time_timer_ensure();
}



void time_start_date_task(lv_obj_t *label_date, lv_obj_t *label_week)
{
    g_lab_date = label_date;
    g_lab_week = label_week;

    time_update_all();   /* 立刻刷一次，避免进天气页还显示写死的 2026-11-25 / 周三 */
    time_timer_ensure();
}

void time_stop_clock_task(void)
{
    if(g_time_timer != NULL)
    {
        lv_timer_del(g_time_timer);
        g_time_timer = NULL;
    }

    g_lab_hour    = NULL;
    g_lab_min     = NULL;
    g_lab_clock   = NULL;
    g_lab_weather = NULL;
    g_lab_date    = NULL;
    g_lab_week    = NULL;
    g_lab_week2   = NULL;
    g_lab_week3   = NULL;
    g_lab_week4   = NULL;
    g_lab_hour2   = NULL;
    g_lab_min2    = NULL;
}

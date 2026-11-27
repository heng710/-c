#ifndef __TIME_UTILS_H
#define __TIME_UTILS_H

#include <stdint.h>
#include <stdbool.h>
#include "lvgl/lvgl.h"

/* 完整时间结构体：年、月、日、星期、时、分、秒 */
typedef struct
{
    uint16_t year;
    uint8_t  mon;
    uint8_t  day;
    uint8_t  week;   /* 0=周日，1=周一，2=周二 ... 6=周六 */
    uint8_t  hour;
    uint8_t  min;
    uint8_t  sec;
}time_info_t;

/**
 * @brief 获取系统完整本地时间（年月日、星期、时分秒）
 * @param t 接收时间信息的结构体指针
 * @return true 获取成功，false 失败
 */
bool time_get_all(time_info_t *t);

/**
 * @brief 格式化：HH:MM:SS   eg: 13:50:22
 */
void time_fmt_hhmmss(char *buf, int buf_len, const time_info_t *t);

/**
 * @brief 格式化：HH 两位小时   eg: 09
 */
void time_fmt_hh(char *buf, int buf_len, const time_info_t *t);

/**
 * @brief 格式化：MM 两位分钟   eg: 05
 */
void time_fmt_mm(char *buf, int buf_len, const time_info_t *t);

/**
 * @brief 格式化：yyyy-MM-dd 星期X HH:MM   eg: 2026-11-26 星期四 15:01
 */
void time_fmt_full(char *buf, int buf_len, const time_info_t *t);

/**
 * @brief 格式化：yyyy-MM-dd   eg: 2026-11-26
 */
void time_fmt_date(char *buf, int buf_len, const time_info_t *t);

/**
 * @brief 格式化：星期X（中文两个字）   eg: 周四
 */
void time_fmt_week(char *buf, int buf_len, const time_info_t *t);

/**
 * @brief 取"今天往后第 day_offset 天"的完整时间（0=今天，1=明天…），跨月跨年自动进位
 * @param t          接收时间信息的结构体指针
 * @param day_offset 往后推的天数
 * @return true 获取成功，false 失败
 */
bool time_get_shift(time_info_t *t, int day_offset);

/**
 * @brief 格式化：某天的星期文字   eg: time_fmt_week_offset(buf, len, 1) -> 明天是"周六"
 */
void time_fmt_week_offset(char *buf, int buf_len, int day_offset);

/**
 * @brief 格式化：某天的日期 yyyy-MM-dd   eg: time_fmt_date_offset(buf, len, 2) -> 后天日期
 */
void time_fmt_date_offset(char *buf, int buf_len, int day_offset);

/**
 * @brief 登录页：小时、分钟是两个独立 label（ui_Label5 / ui_Label8），中间 ":" 是 ui_Label7
 * @param label_hour 小时 label（ui_Label5）
 * @param label_min  分钟 label（ui_Label8）
 * @note  调用时会立刻刷一次当前时间，然后每 1 秒自动刷新
 */
void time_start_clock_task(lv_obj_t *label_hour, lv_obj_t *label_min);

/**
 * @brief 天气页：小时、分钟两个 label（ui_hour / ui_men）
 * @note  和登录页那组指针完全分开，两边同时用不会互相抢
 */
void time_start_clock_task2(lv_obj_t *label_hour, lv_obj_t *label_min);

/**
 * @brief 天气页：日期 label（ui_date）+ 星期 label（ui_week），只换文字内容，不动字号/位置
 * @param label_date 日期 label（ui_date，内容 2026-11-26）
 * @param label_week 星期 label（ui_week，内容 周四）
 * @note  调用时会立刻刷一次，之后每 1 秒自动刷新（跨天会自动变）
 */
void time_start_date_task(lv_obj_t *label_date, lv_obj_t *label_week);

//天气第二天的星期 label（今天+1 天）：ui_Label23
void time_start_date_task2(lv_obj_t *label_week);

//天气第三天的星期 label（今天+2 天）：ui_Label26
void time_start_date_task3(lv_obj_t *label_week);

//天气第四天的星期 label（今天+3 天）：ui_Label27
void time_start_date_task4(lv_obj_t *label_week);

/**
 * @brief 天气页备用：一个整串时间 label（HH:MM:SS）+ 一个日期星期 label
 * @param label_clock   整串时间 label
 * @param label_weather 日期+星期+时分 label
 */
void time_start_refresh_task(lv_obj_t *label_clock, lv_obj_t *label_weather);

/**
 * @brief 停止刷新并解绑所有 label（退出程序时调用）
 */
void time_stop_clock_task(void);

#endif

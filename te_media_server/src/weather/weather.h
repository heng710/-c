/* =========================================================================
 * weather.h —— 服务器端天气模块（单独一个 .c 文件，不掺进 main.c）
 *
 * 编译：cd src && make（或见根目录 Makefile）
 * 依赖：sudo apt install libcurl4-openssl-dev ca-certificates
 *
 * 对外只暴露 4 个函数：
 *   weather_set_push_cb(cb)  main.c 注册一个"给所有人发一行"的回调
 *   weather_start()          起后台线程：抓一次，之后每 2 小时抓一次
 *   weather_request(fd)      某个客户端问天气，立刻回它一份缓存
 *
 * 下发给客户端的一行长这样（'\n' 结尾，一行内字段用 '|' 隔开）：
 *   @weather|23|45|2|东北风|晴|9/20|10/21|8/19|晴|多云|小雨
 *            温 湿 风 风向 天气 明天  后天  大后天 明 后 大后(天气文字，板子用它换图)
 * ========================================================================= */

#ifndef WEATHER_H
#define WEATHER_H

/* main.c 注册"把一行文本发给所有在线连接"的回调（内部用 broadcast 逻辑） */
void weather_set_push_cb(void (*cb)(const char *line));

/* 启动天气线程（在 main 里 listen 之后调一次即可） */
void weather_start(void);

/* 给 fd 立刻回一份当前缓存的天气（没有缓存就回一行占位） */
void weather_request(int fd);

#endif

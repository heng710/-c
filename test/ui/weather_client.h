/* =========================================================================
 * weather_client.h —— 板子端天气显示（只负责"拆包 + 刷控件"）
 *
 * 数据来源：服务器一行  @weather|温度|湿度|风力|风向|天气|明温|后温|大后温|明天气|后天 气|大后天
 *
 * 调用顺序：
 *   weather_client_init()  在 ui_weather_screen_init() 末尾调一次（建小图轮换定时器）
 *   weather_client_feed()  收到 '@' 开头的行时丢进来（由 chat_client 的轮询分发）
 *   weather_client_request() 进天气页时调一次，向服务器要一份缓存
 * ========================================================================= */

#ifndef WEATHER_CLIENT_H
#define WEATHER_CLIENT_H

void weather_client_init(void);
void weather_client_feed(const char *line);
void weather_client_request(void);

#endif

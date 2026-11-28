# 车机 UI（LVGL 8.3 + RK3568 framebuffer）

1024×600、32 位色，交叉编译 aarch64，界面全部在 `ui/` 下。

## 目录

| 路径 | 作用 |
|---|---|
| `main.c` | 入口：lv_init → fbdev/evdev → ui_init → 拉起 mplayer |
| `lvgl/` `lv_drivers/` | LVGL 8.3 与显示/输入驱动，不要改 |
| `ui/ui.c` `ui/ui.h` | SquareLine 生成的骨架：页面切换、登录页逻辑、动画 |
| `ui/screens/` | 七个页面：signup 登录注册 / home 主页 / chat 聊天 / weather 天气 / music 音乐 / video 视频 / game 井字棋 |
| `ui/fonts/` `ui/images/` | 字体和图片（.c 形式内嵌，不读文件） |
| `ui/net_client.c` | socket：登录、注册、长连接收发（接收线程 + 队列） |
| `ui/chat_client.c` | 聊天的 5 个会话、历史、陌生人、`to:名字:内容` |
| `ui/music_player.c` `ui/video_player.c` | mplayer 进程控制（播放/暂停/音量/进度） |
| `ui/weather_client.c` | 把 `@weather|...` 行解析到天气页 |
| `ui/time_utils.c` `ui/buzzer.c` | 取本地时间、蜂鸣器 |

## 编译

```
make          # 出 demo
make clean    # 清 demo 和 .o
```

服务器地址在 `ui/net_client.c` 里写死 `192.168.171.8:12345`，换服务器改那一处。

## 已知约定

- 新增页面：在 `ui/screens/` 加 .c/.h 即可，Makefile 用 `find` 自动收集。
- 字体按页裁剪过，`ui_font_weather` 是全字库，其余字体只含本页用到的字。
- 新加中文文案前先确认对应字体里有那个汉字，否则显示空白。

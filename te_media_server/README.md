# te_media_server —— 目录说明

原来一个 main.c 塞了 900 多行，现在按功能拆开：**main.c 只负责初始化 + accept**，
其它每件事都在自己的文件夹里，谁也不用看别人的代码。

```
te_media_server/
├── Makefile                 # make 一键编译
├── README.md                # 本文件
└── src/
    ├── main.c               # 入口：app_init() → bind/listen → 天气 → accept 循环
    ├── app/                 # 公共层
    │   ├── app.h            #   MAX_CONN、user_t、全局变量 extern、发送工具声明
    │   └── app.c            #   全局变量定义、app_init()、send_line/send_reply/
    │                        #   send_chat/broadcast_raw/send_line_all
    ├── user/                # 账号表（内核链表）
    │   ├── user.h
    │   └── user.c           #   user_add/user_check/user_bind_fd/user_fd_get/...
    ├── conn/                # 在线连接表：fd + 名字认人
    │   ├── conn.h
    │   └── conn.c           #   conn_add/del/set_name/display_name/fd_by_display_name
    ├── chat/                # 纯文本聊天 to:目标:内容
    │   ├── chat.h
    │   └── chat.c           #   handle_plain_chat
    ├── protocol/            # 协议分发
    │   ├── protocol.h
    │   └── protocol.c       #   handle_line：JSON(login/reg/ping/chat_*) + 文本
    ├── client/              # 每个客户端一个线程
    │   ├── client.h
    │   └── client.c         #   client_routine：recv → 切 '\n' → handle_line
    ├── weather/             # 天气（HTTPS + cJSON + 缓存 + 推送）
    │   ├── weather.h
    │   └── weather.c
    ├── cJSON.c / cJSON.h    # 第三方 JSON 库（老版本 1.x）
    └── kernel_list.h        # 第三方内核链表
```

## 编译

```bash
make                    # 产物 ./server
./server
```

不想用 make，手写也行：

```bash
gcc $(find src -name '*.c') -Wall -O2 -pthread -lcurl -o server
```

依赖：`sudo apt install libcurl4-openssl-dev ca-certificates`

## 调用链

```
main()                       main.c
 ├─ app_init()               app/app.c      建链表 + 默认账号 zhang/123
 ├─ weather_set_push_cb()    app/app.c      send_line_all 交给天气模块
 ├─ weather_start()         weather/weather.c
 └─ accept() ──► client_routine()           client/client.c
                  ├─ conn_add()             conn/conn.c    登记连接
                  ├─ recv → 按 '\n' 切包
                  └─ handle_line()          protocol/protocol.c
                       ├─ name:xxx          conn/conn.c
                       ├─ whoami            protocol.c    回 #fd
                       ├─ weather           weather/weather.c
                       ├─ login/reg         user/user.c
                       └─ to:目标:内容       chat/chat.c
                            └─ broadcast_raw()  app/app.c
```

## 改动提醒

- 全局变量（`g_users`、`g_lock`、`g_conn` 等）只在 `app/app.c` 定义一次，其它文件通过 `app/app.h` 的 `extern` 使用。
- 发送一律走 `app/app.c` 里的 `send_line` / `send_reply` / `broadcast_raw`，别在业务代码里直接 `send`。
- 新增模块：在 `src/` 下建文件夹写 `.c/.h`，Makefile 用 `find` 自动收录，不用改编译脚本。

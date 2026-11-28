/* =========================================================================
 * net_client.c —— 板子（RK3568）上的登录/注册 TCP 客户端
 * -------------------------------------------------------------------------
 * 这个文件的职责只有一个：把账号密码发给 Ubuntu 那边的服务器，
 * 把服务器回的 {"ok":0/1} 翻译成一个整数返回给 UI 层。
 *
 * 协议约定（和服务端 main.c 严格对齐，改一边必须改另一边）：
 *
 *   请求：{"type":"login","username":"zhang","password":"123"}\n
 *         {"type":"reg",  "username":"zhang","password":"123"}\n
 *   应答：{"type":"login_ack","ok":1,"msg":"ok"}\n
 *         {"type":"reg_ack",  "ok":0,"msg":"exists"}\n
 *
 *   两条铁律：
 *   1) 每条 JSON 后面必须跟一个 '\n' —— 服务端是靠 memchr 找 '\n' 切包的，
 *      没有它服务端永远认为"这一包还没收完"，你就一直卡着等应答。
 *   2) 一次请求 = 一次连接（发完收完就 close），不做长连接。
 *      简单、不会残留状态，代价只是多几次三次握手，局域网里感觉不到。
 *
 * 返回码约定（UI 层只用这几个数做判断）：
 *    0   成功
 *   -1   连不上服务器 / 服务器没应答 / 收到的东西是坏的
 *   -2   服务器明确拒绝（登录：账号密码错；注册：用户名已存在）
 *   -3   输入为空（本地就挡掉，根本不发网络请求）
 * ========================================================================= */

#include "net_client.h"

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>       /* 长连接的接收线程 */

/* =========================================================================
 * 一、连接：非阻塞 connect + select 等超时
 * -------------------------------------------------------------------------
 * 为什么不用阻塞 connect？
 *   本函数是在 LVGL 主线程里被按钮回调调用的。阻塞 connect 在服务器
 *   关机、网线掉了的情况下会卡几十秒（内核默认的 SYN 重试时间），
 *   这段时间界面完全冻住，用户以为死机了。
 *   改成"非阻塞 + select 最多等 1.5 秒"，最坏情况也只顿一下。
 * ========================================================================= */

/* 等 fd 变成可读/可写。
 * for_write = 1 等可写（connect 完成用），= 0 等可读（收数据用）
 * 返回 1 就绪，0 超时，-1 select 出错 */
static int wait_fd(int fd, int for_write, int ms)
{
    fd_set fs;
    struct timeval tv;
    int r;

    FD_ZERO(&fs);
    FD_SET(fd, &fs);

    /* select 的时间结构是 秒 + 微秒，不是单个毫秒数 */
    tv.tv_sec  = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;

    if (for_write) r = select(fd + 1, NULL, &fs, NULL, &tv);
    else           r = select(fd + 1, &fs, NULL, NULL, &tv);

    if (r > 0)  return 1;
    if (r == 0) return 0;
    return -1;
}

/* 建一条到服务器的连接。
 * 成功返回已连接的 fd（读写超时都设好了），失败返回 -1 并把原因写进 err */
static int net_connect(char *err, size_t err_len)
{
    int fd;
    int r;
    int soerr = 0;                   /* 延迟错误码，connect 的真正结果 */
    socklen_t sl;
    struct sockaddr_in addr;
    struct timeval tv;

    /* 1) 建 socket：IPv4 + TCP（SOCK_STREAM = 面向连接的流式） */
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
    {
        snprintf(err, err_len, "SOCKET FAIL");
        return -1;
    }

    /* 2) 目标地址。memset 是必须的：
     *    sockaddr_in 结构里有个 sin_zero[8] 填充字段，不清零会带着栈上的
     *    垃圾数据，某些内核/驱动会因此 connect 失败，这个坑非常隐蔽。 */
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;                  /* IPv4 */
    addr.sin_port        = htons(NET_SERVER_PORT);   /* 端口必须转网络字节序 */
    addr.sin_addr.s_addr = inet_addr(NET_SERVER_IP); /* 点分十进制 → 32 位整数 */

    /* 3) 先改成非阻塞，这样 connect 不会把调用线程卡住 */
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);

    /* 4) 发起连接。
     *    非阻塞模式下 connect 一般不会立刻成功，而返回 -1 且 errno==EINPROGRESS，
     *    意思是"三次握手已经发出去了，结果等会儿通知你"。
     *    这一步不算失败，继续往下等。 */
    r = connect(fd, (struct sockaddr *)&addr, sizeof(addr));
    if (r < 0 && errno != EINPROGRESS)
    {
        /* 真失败：地址不合法、没路由、协议不对…… */
        snprintf(err, err_len, "CONNECT FAIL");
        close(fd);
        return -1;
    }

    /* 5) 等握手结果：fd 变成"可写"代表有结果了，
     *    但到底是成功还是失败，得看 SO_ERROR 里报什么。 */
    if (r < 0)
    {
        sl = sizeof(soerr);
        if (wait_fd(fd, 1, NET_CONNECT_MS) != 1 ||      /* 1.5 秒内没反应 = 不可达 */
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl) != 0 ||
            soerr != 0)                                 /* 有错误码 = 连不上 */
        {
            snprintf(err, err_len, "SERVER OFFLINE");
            close(fd);
            return -1;
        }
    }

    /* 6) 连上了：恢复阻塞模式，但用 SO_RCVTIMEO / SO_SNDTIMEO 给收发加超时，
     *    这样后面的 recv 最多等 3 秒，不会永久卡住。 */
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);

    tv.tv_sec  = NET_IO_MS / 1000;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    return fd;
}

/* =========================================================================
 * 二、收发：send 一次不保证发完，recv 一次也不保证收全
 * -------------------------------------------------------------------------
 * TCP 是字节流，不是消息流：
 *   - send(fd, buf, 100) 可能只发出去 60 字节，剩下 40 得再发一次；
 *   - recv(fd, buf, 512) 可能只回来 5 字节（比如 '{"ty'），剩下的再收。
 * 所以两个方向都得自己循环，直到"凑够" / 直到"遇到 '\n'"。
 * ========================================================================= */

/* 把 len 个字节完整发出去；返回 0 成功，-1 失败
 * 注意：send 返回 0 也当失败处理，不能当成"发完了" */
static int send_all(int fd, const char *buf, size_t len)
{
    size_t done = 0;

    while (done < len)
    {
        int n = (int)send(fd, buf + done, len - done, 0);
        if (n <= 0) return -1;               /* -1 出错，0 也算异常 */
        done += (size_t)n;
    }
    return 0;
}

/* 一次收一个字节，直到遇到 '\n' 或对端关闭。
 * 为什么这么"笨"地一个字节一个字节收？
 *   应答只有 60 字节左右，代价可忽略；好处是天然就实现了"按 '\n' 切包"，
 *   读到 '\n' 就正好是一条完整消息，不存在半包、粘包的问题。
 * 返回 0 拿到了一条（out 里是去掉 '\n' 的内容），-1 什么都没拿到 */
static int recv_line(int fd, char *out, size_t len)
{
    size_t used = 0;

    if (len == 0) return -1;
    out[0] = '\0';

    while (used + 1 < len)                   /* 留 1 字节给结尾的 '\0' */
    {
        char c;
        int  n = (int)recv(fd, &c, 1, 0);

        if (n <= 0) return (used > 0) ? 0 : -1;   /* 对端关了：收到多少算多少 */
        if (c == '\n') { out[used] = '\0'; return 0; }
        if (c == '\r') continue;                  /* 兼容 \r\n 换行，丢掉 \r */

        out[used++] = c;
        out[used]   = '\0';                       /* 边收边保证是合法字符串 */
    }
    return 0;                                     /* 缓冲满了，先返回已有的 */
}

/* =========================================================================
 * 三、一次完整的"问一句、答一句"
 * -------------------------------------------------------------------------
 * 建连 → 发 JSON + '\n' → 收一行应答 → 关连接
 * 返回 0 成功，-1 失败（原因写进 err） */
int net_request(const char *json, char *resp, size_t resp_len,
                char *err, size_t err_len)
{
    int  fd;
    char frame[512];

    if (resp && resp_len) resp[0] = '\0';
    if (err && err_len)   err[0]  = '\0';

    fd = net_connect(err, err_len);
    if (fd < 0) return -1;

    /* 统一在这里补帧尾：调用方只管拼 JSON，不用记着加 '\n' */
    snprintf(frame, sizeof(frame), "%s\n", json);

    if (send_all(fd, frame, strlen(frame)) != 0)
    {
        if (err && err_len) snprintf(err, err_len, "SEND FAIL");
        close(fd);                            /* 不管成败都得 close，否则 fd 泄漏 */
        return -1;
    }

    if (recv_line(fd, resp, resp_len) != 0)
    {
        if (err && err_len) snprintf(err, err_len, "NO RESPONSE");
        close(fd);
        return -1;
    }

    close(fd);
    return 0;
}

/* =========================================================================
 * 四、从应答里抠数字
 * -------------------------------------------------------------------------
 * 板子这边没引 cJSON（不想为一个字段再拖一整个库进来），
 * 用最土但够用的办法：找到 "ok" 这个键，跳过冒号和空格，读数字。
 *
 * 能认：  {"type":"login_ack","ok":1,"msg":"ok"}
 *         {"ok": 0}
 *         {"ok":"1"}         （值带引号也认）
 * 认不出来就返回 def */
static int json_get_int(const char *json, const char *key, int def)
{
    const char *p = strstr(json, key);

    if (p == NULL) return def;

    p += strlen(key);                                  /* 跳到键名末尾 */
    while (*p == ' ' || *p == ':' || *p == '\t') p++;  /* 跳过 : 与空白 */
    if (*p == '"') p++;                                /* 字符串形式跳引号 */
    if (*p < '0' || *p > '9') return def;              /* 不是数字，认不出 */

    return atoi(p);                                    /* "0"/"1" → 0/1 */
}

/* =========================================================================
 * 五、发一条认证请求，把结果拆成 1/0/错误
 * -------------------------------------------------------------------------
 * req_type 是 "login" 或 "reg"，服务端按这个字段走不同分支。
 * 返回 1 通过 / 0 被拒 / -1 网络错 / -2 应答格式不对 */
static int net_auth(const char *req_type, const char *user, const char *pwd,
                    char *err, size_t err_len)
{
    char req[256];
    char frame[512];
    char resp[512];
    char expect[32];
    int  fd;
    int  ok;
    int  tries;

    /* 一句话说明为什么这里要自己收发、不再用 net_request：
     * 服务器 accept 之后会主动往这条连接补发"群聊历史 / 离线消息"，
     * 这些行可能在 ack 前面先到。net_request 只读第一行，就会把一行
     * "#4" 或者 "[laoli]|群|..." 当成应答，ok 抠不出来 → 报 BAD RESPONSE。
     * 所以这里改成：读到含 "<type>_ack" 的那一行为止，中间的行直接跳过。 */

    /* 拼请求 JSON。
     * 这里没做字符转义：两个输入框都用 accepted_chars 限制成只能打字母数字，
     * 不会出现引号、反斜杠这种能把 JSON 拼坏的东西。
     * 以后要是放开中文/符号输入，这里必须补转义。 */
    snprintf(req, sizeof(req),
             "{\"type\":\"%s\",\"username\":\"%s\",\"password\":\"%s\"}",
             req_type, user, pwd);

    snprintf(expect, sizeof(expect), "%s_ack", req_type);   /* login_ack / reg_ack */

    fd = net_connect(err, err_len);
    if (fd < 0) return -1;

    snprintf(frame, sizeof(frame), "%s\n", req);
    if (send_all(fd, frame, strlen(frame)) != 0)
    {
        if (err && err_len) snprintf(err, err_len, "SEND FAIL");
        close(fd);
        return -1;
    }

    resp[0] = '\0';

    for (tries = 0; tries < 8; tries++)          /* 最多跳过 8 行服务器主动推的消息 */
    {
        int r = recv_line(fd, resp, sizeof(resp));

        if (strstr(resp, expect) != NULL) break; /* 找到应答行，收工 */

        resp[0] = '\0';
        if (r != 0) break;                       /* 断线 / 超时，没有更多可读了 */
    }

    close(fd);

    ok = json_get_int(resp, "\"ok\"", -1);         /* 注意带引号，是找键名 */
    if (ok != 0 && ok != 1)
    {
        if (err && err_len) snprintf(err, err_len, "BAD RESPONSE");
        return -2;                                 /* 回了看不懂的东西 */
    }

    return ok;
}

/* =========================================================================
 * 六、登录
 * -------------------------------------------------------------------------
 * 返回 0 成功 / -1 网络问题 / -2 账号密码错 / -3 输入为空 */
int net_login(const char *user, const char *pwd, char *msg, size_t msg_len)
{
    char err[64];
    int  ok;

    if (msg && msg_len) msg[0] = '\0';

    /* 本地先挡空输入：省一次网络往返，也不让服务端拿空串去查表 */
    if (user == NULL || pwd == NULL || user[0] == '\0' || pwd[0] == '\0')
    {
        if (msg && msg_len) snprintf(msg, msg_len, "EMPTY INPUT");
        return -3;
    }

    ok = net_auth("login", user, pwd, err, sizeof(err));

    if (ok == -1)
    {
        if (msg && msg_len) snprintf(msg, msg_len, "%s", err);   /* SERVER OFFLINE 等 */
        return -1;
    }
    if (ok == -2)
    {
        if (msg && msg_len) snprintf(msg, msg_len, "BAD RESPONSE");
        return -1;
    }
    if (ok == 1)
    {
        if (msg && msg_len) snprintf(msg, msg_len, "LOGIN OK");
        return 0;
    }

    if (msg && msg_len) snprintf(msg, msg_len, "WRONG USER OR PWD");
    return -2;
}

/* =========================================================================
 * 七、注册
 * -------------------------------------------------------------------------
 * 注册的"查重"是服务端做：它拿到名字先遍历链表，有同名就回 ok=0，
 * 没有才 malloc 一个节点插进链表、再回 ok=1。
 * 客户端只负责把 0/1 翻译成人能看懂的话。
 *
 * 返回 0 成功 / -1 网络问题 / -2 用户名已存在 / -3 输入为空 */
int net_register(const char *user, const char *pwd, char *msg, size_t msg_len)
{
    char err[64];
    int  ok;

    if (msg && msg_len) msg[0] = '\0';

    if (user == NULL || pwd == NULL || user[0] == '\0' || pwd[0] == '\0')
    {
        if (msg && msg_len) snprintf(msg, msg_len, "EMPTY INPUT");
        return -3;
    }

    ok = net_auth("reg", user, pwd, err, sizeof(err));

    if (ok == -1)
    {
        if (msg && msg_len) snprintf(msg, msg_len, "%s", err);
        return -1;
    }
    if (ok == -2)
    {
        if (msg && msg_len) snprintf(msg, msg_len, "BAD RESPONSE");
        return -1;
    }
    if (ok == 1)
    {
        if (msg && msg_len) snprintf(msg, msg_len, "REG OK");
        return 0;
    }

    if (msg && msg_len) snprintf(msg, msg_len, "NAME ALREADY EXISTS");
    return -2;
}

/* =========================================================================
 * 八、长连接：登录之后这条连接不关，聊天全程复用它
 * -------------------------------------------------------------------------
 * 和前面的 net_login 有什么区别？
 *   net_login    ：连 → 发 → 收 ack → close，一次性的，适合注册/临时查询
 *   net_link_open：连 → 发 → 收 ack → 【留住 fd】→ 起接收线程
 *
 * 为什么必须留住？
 *   关了连接 fd 就被内核回收，下一个连接可能又拿到同一个号。
 *   聊天要"服务器主动推消息"，只有一条一直开着的连接才能收到。
 *
 * 线程模型：
 *   [recv 线程]  只做 recv + 按 '\n' 切包 + 入队，绝不碰 LVGL
 *   [LVGL 主线程] 用 net_link_poll() 从队列取消息、刷界面
 *   两边靠一把队列锁交接，这是唯一安全的方式（LVGL 不是线程安全的）。
 * ========================================================================= */

#define LINK_QNUM   16                      /* 收件队列容量（条） */
#define LINK_QLEN   256                     /* 每条最大字节 */

static int              g_link_fd   = -1;   /* 长连接的 fd，-1 表示没连 */
static volatile int     g_link_run  = 0;    /* 接收线程是否该继续跑 */
static char             g_link_user[32];    /* 登录的用户名 */
static pthread_t        g_link_tid;
static pthread_mutex_t  g_link_wlock = PTHREAD_MUTEX_INITIALIZER;  /* 保护 send */
static pthread_mutex_t  g_link_qlock = PTHREAD_MUTEX_INITIALIZER;  /* 保护队列 */

static char g_link_q[LINK_QNUM][LINK_QLEN];
static int  g_link_qhead = 0;               /* 取的位置 */
static int  g_link_qtail = 0;               /* 放的位置 */

/* 下面两个只有接收线程用，不用加锁 */
static char   g_link_rx[2048];
static size_t g_link_used = 0;

/* 收到一条就入队。队列满了丢新的，不阻塞接收线程 */
static void link_push(const char *line)
{
    int next = (g_link_qtail + 1) % LINK_QNUM;

    pthread_mutex_lock(&g_link_qlock);
    if (next != g_link_qhead)               /* 不满才放 */
    {
        snprintf(g_link_q[g_link_qtail], LINK_QLEN, "%s", line);
        g_link_qtail = next;
    }
    pthread_mutex_unlock(&g_link_qlock);
}

/* 接收线程：一直 recv，切包，扔进队列 */
static void *link_recv_thread(void *arg)
{
    (void)arg;

    while (g_link_run && g_link_fd >= 0)
    {
        char buf[512];
        int  n = recv(g_link_fd, buf, sizeof(buf), 0);

        if (n == 0) break;                  /* 服务器断开 */

        if (n < 0)
        {
            /* socket 上设了 3 秒读超时，到点会返回 EAGAIN。
             * 这不是错误，正好拿来当"定时醒来检查是否需要退出" */
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
                continue;
            break;
        }

        if (g_link_used + (size_t)n > sizeof(g_link_rx))
            g_link_used = 0;

        memcpy(g_link_rx + g_link_used, buf, (size_t)n);
        g_link_used += (size_t)n;

        char *line = g_link_rx;
        while (1)
        {
            char *nl = memchr(line, '\n', g_link_used - (size_t)(line - g_link_rx));
            if (nl == NULL) break;

            *nl = '\0';
            if (nl > line) link_push(line);
            line = nl + 1;
        }

        g_link_used -= (size_t)(line - g_link_rx);
        memmove(g_link_rx, line, g_link_used);
    }

    g_link_run = 0;
    return NULL;
}

/* 连接 + 登录，成功后这条连接就一直留着。
 * 返回 0 成功 / -1 网络错 / -2 账号密码错 / -3 空输入 */
int net_link_open(const char *user, const char *pwd, char *msg, size_t msg_len)
{
    char req[256];
    char frame[512];
    char resp[512];
    char err[64];
    int  fd;
    int  ok;

    if (msg && msg_len) msg[0] = '\0';

    net_link_close();                       /* 有旧连接先断掉，避免重复登录 */

    if (user == NULL || pwd == NULL || user[0] == '\0' || pwd[0] == '\0')
    {
        if (msg && msg_len) snprintf(msg, msg_len, "EMPTY INPUT");
        return -3;
    }

    fd = net_connect(err, sizeof(err));
    if (fd < 0)
    {
        if (msg && msg_len) snprintf(msg, msg_len, "%s", err);
        return -1;
    }

    /* 先在这条连接上把登录做完 */
    snprintf(req, sizeof(req),
             "{\"type\":\"login\",\"username\":\"%s\",\"password\":\"%s\"}",
             user, pwd);
    snprintf(frame, sizeof(frame), "%s\n", req);

    if (send_all(fd, frame, strlen(frame)) != 0)
    {
        close(fd);
        if (msg && msg_len) snprintf(msg, msg_len, "SEND FAIL");
        return -1;
    }

    /* ---------------------------------------------------------------------
     * 收登录回包，但第一行不一定是 login_ack
     * ---------------------------------------------------------------------
     * 服务器 accept 之后会先发一行 "#4"，告诉客户端"你是 4 号"。
     * 所以这里不能只读一行就当结论，否则读到的 "#4" 不是 JSON，
     * ok 取不到 → 误报 BAD RESPONSE（界面上的"糟糕的回复"就是这么来的）。
     *
     * 做法：一直读到含 login_ack 的那行为止（最多几行），
     *       途中遇到的行（比如 "#4"）先存起来，登录成功后再塞进消息队列，
     *       聊天那边就能直接拿到自己的 fd 号。
     * --------------------------------------------------------------------- */
    {
        char saved[8][128];          /* 登录回包前面可能夹着好几行：离线消息 / 群聊 / #fd */
        int  nsaved     = 0;
        int  tries      = 0;
        int  got        = 0;
        int  i;

        resp[0] = '\0';

        while (tries++ < 12)                     /* 12 行以内总能读到 login_ack */
        {
            if (recv_line(fd, resp, sizeof(resp)) != 0) break;

            if (strstr(resp, "login_ack") != NULL) { got = 1; break; }

            /* 不是登录回包：可能是 "#4"，也可能是补发给我的离线消息，
             * 全部先存着，登录成功后按顺序塞进消息队列，聊天那边就能看到 */
            if (resp[0] != '\0' && nsaved < (int)(sizeof(saved) / sizeof(saved[0])))
                snprintf(saved[nsaved++], sizeof(saved[0]), "%s", resp);
            resp[0] = '\0';
        }

        if (!got)
        {
            close(fd);
            if (msg && msg_len) snprintf(msg, msg_len, "NO RESPONSE");
            return -1;
        }

        /* 登录成功：从这一刻起这条连接不再关闭 */
        g_link_fd = fd;
        snprintf(g_link_user, sizeof(g_link_user), "%s", user);
        g_link_used = 0;
        g_link_qhead = g_link_qtail = 0;
        g_link_run = 1;

        /* 刚才被跳过的那几行（#fd / 离线消息 / 群聊）补进队列，别丢了 */
        for (i = 0; i < nsaved; i++)
            link_push(saved[i]);
    }

    ok = json_get_int(resp, "\"ok\"", -1);
    if (ok != 1)
    {
        net_link_close();
        if (msg && msg_len)
            snprintf(msg, msg_len, (ok == 0) ? "WRONG USER OR PWD" : "BAD RESPONSE");
        return -2;
    }

    if (pthread_create(&g_link_tid, NULL, link_recv_thread, NULL) != 0)
    {
        g_link_run = 0;
        g_link_fd  = -1;
        close(fd);
        if (msg && msg_len) snprintf(msg, msg_len, "THREAD FAIL");
        return -1;
    }
    pthread_detach(g_link_tid);

    if (msg && msg_len) snprintf(msg, msg_len, "LOGIN OK");
    return 0;
}

/* 只连接、不登录。给"用 fd 区分人"的模式用。
 * 返回 0 成功 / -1 连不上 */
int net_link_open_raw(void)
{
    char err[64];
    int  fd;

    net_link_close();               /* 有旧连接先断，避免同时挂两条 */

    fd = net_connect(err, sizeof(err));
    if (fd < 0) return -1;

    g_link_fd   = fd;
    /* 注意：这里不清 g_link_user —— 掉线重连时还沿用上次登录的账号名，
     * 聊天里才一直是 qqq，而不是退回 zhang/userN */
    g_link_used = 0;
    g_link_qhead = g_link_qtail = 0;
    g_link_run  = 1;

    if (pthread_create(&g_link_tid, NULL, link_recv_thread, NULL) != 0)
    {
        g_link_run = 0;
        g_link_fd  = -1;
        close(fd);
        return -1;
    }
    pthread_detach(g_link_tid);

    return 0;
}

/* 当前长连接的 fd，没连上返回 -1 */
int net_link_fd(void)
{
    return g_link_fd;
}

/* 在这条长连接上发一条 JSON（自动补 '\n'）。0 成功 / -1 没连接或失败 */
int net_link_send_json(const char *json)
{
    char frame[512];
    int  ret;

    if (json == NULL || g_link_fd < 0) return -1;

    snprintf(frame, sizeof(frame), "%s\n", json);

    pthread_mutex_lock(&g_link_wlock);      /* 发送可能被多个界面回调同时调 */
    ret = send_all(g_link_fd, frame, strlen(frame));
    pthread_mutex_unlock(&g_link_wlock);

    return ret;
}

/* 从队列取一条消息：1 取到 / 0 没有。只在 LVGL 主线程调 */
int net_link_poll(char *out, size_t len)
{
    int has = 0;

    if (out == NULL || len == 0) return 0;

    pthread_mutex_lock(&g_link_qlock);
    if (g_link_qhead != g_link_qtail)
    {
        snprintf(out, len, "%s", g_link_q[g_link_qhead]);
        g_link_qhead = (g_link_qhead + 1) % LINK_QNUM;
        has = 1;
    }
    pthread_mutex_unlock(&g_link_qlock);

    return has;
}

/* 连接是否还活着 */
int net_link_alive(void)
{
    return (g_link_run && g_link_fd >= 0) ? 1 : 0;
}

/* 当前登录的用户名，没登录返回空串 */
const char *net_link_user(void)
{
    return g_link_user;
}

/* 主动断开。注意顺序：先让线程停，再 shutdown，最后 close */
void net_link_close(void)
{
    int fd = g_link_fd;

    g_link_run = 0;
    g_link_fd  = -1;

    if (fd >= 0)
    {
        shutdown(fd, SHUT_RDWR);    /* 让阻塞在 recv 的线程立刻返回 */
        close(fd);
    }
}

/* 退出账号：断开长连接 + 把登录名清掉。
 * 不清 g_link_user 的话，重连时还会冒用上一个账号（聊天里就串号了）。
 * 主页点 × 走这一条，之后登录页输入新账号就是新账号。 */
void net_link_logout(void)
{
    net_link_close();
    g_link_user[0] = '\0';
}


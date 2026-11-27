// chat.c —— 纯文本聊天，发给客户端的形式：[名字]|群/me|内容
#include "chat.h"
#include "../conn/conn.h"

// to:群:内容    → 广播，除自己以外的人都能收到
// to:5:内容     → 只发 fd 5（真私聊，不在线就回 !5 offline）
// to:me:内容    → 发回自己（"自己"那个会话走这条，消息确实绕了服务器一圈）
// to:名字:内容  → 按名字找 fd（zhang/laoli/xiaomei/userN，或客户端声明的名字）
void handle_plain_chat(int fd, const char *line)
{
    char        target[24] = "群";      // 默认群聊
    char        from[24];
    char        prefix[40];
    char        out[420];
    const char *content = line;
    const char *p, *c;
    size_t      n;
    int         dfd;
    int         is_self;

    // 拆 to:目标:内容（只切前两个 ':'，内容里再有 ':' 不影响）
    if (strncmp(line, "to:", 3) == 0)
    {
        p = line + 3;
        c = strchr(p, ':');
        if (c != NULL)
        {
            n = (size_t)(c - p);
            if (n > sizeof(target) - 1) n = sizeof(target) - 1;
            memcpy(target, p, n);
            target[n] = '\0';
            content = c + 1;
        }
    }

    // 内容里不能有 '|'，否则客户端拆段会错位
    {
        char *bad = strchr((char *)content, '|');
        if (bad != NULL) *bad = '/';
    }

    conn_display_name(fd, from, sizeof(from));
    snprintf(prefix, sizeof(prefix), "[%s]", from);

    // 1. 群聊
    if (strcmp(target, "群") == 0 || strcmp(target, "all") == 0 ||
        strcmp(target, "group") == 0)
    {
        snprintf(out, sizeof(out), "%s|群|%s\n", prefix, content);
        broadcast_raw(fd, out);         // 自己收不到（本地已经显示过）
        return;
    }

    // 2. 算出发给谁
    if (strcmp(target, "me") == 0 || strcmp(target, "self") == 0)
    {
        dfd = fd;                       // 发给自己
    }
    else if (target[0] >= '0' && target[0] <= '9')
    {
        int want = atoi(target);
        dfd = conn_has(want) ? want : -1;   // 数字 = fd，要先确认在线
    }
    else
    {
        dfd = conn_fd_by_display_name(target);  // 名字 → fd
    }

    if (dfd < 0)
    {
        snprintf(out, sizeof(out), "!%s offline\n", target);   // 只告诉发送者
        send_line(fd, out);
        printf("%s 私聊 %s：对方不在线\n", prefix, target);
        return;
    }

    // 3. 单发（dfd 可能等于自己 → 自己发自己）
    is_self = (dfd == fd);
    snprintf(out, sizeof(out), "%s|me|%s\n", prefix, content);
    send_line(dfd, out);

    if (is_self)
        printf("%s 发给自己：%s\n", prefix, content);
    else
        printf("%s 私聊 → %s：%s\n", prefix, target, content);
}

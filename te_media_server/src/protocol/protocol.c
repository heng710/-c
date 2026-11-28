// protocol.c —— 协议分发：先按 JSON 解，解不开就按纯文本处理
// JSON 分支：login / reg / ping / chat_private / chat_group（板子已不用，留着兼容）
// 文本分支：name:xxx 声明名字、whoami 问 fd、weather 要天气、to:目标:内容 聊天
#include "protocol.h"
#include "../cJSON.h"
#include "../user/user.h"
#include "../conn/conn.h"
#include "../chat/chat.h"
#include "../weather/weather.h"

void handle_line(int fd, const char *line)
{
    cJSON *root, *type, *u, *p;
    char   me[32] = {0};      // 这条连接是谁（登录过才有）
    int    ok = 0;

    // 1) 先试着当 JSON 解
    root = cJSON_Parse(line);
    if (root == NULL)
    {
        // ---- 纯文本 ----

        // 声明名字：name:laoli
        if (strncmp(line, "name:", 5) == 0)
        {
            conn_set_name(fd, line + 5);
            printf("声明名字 fd=%d → %s\n", fd, line + 5);
            return;
        }

        // 问自己是几号：whoami → 回 #4
        if (strcmp(line, "whoami") == 0)
        {
            char buf[32];
            snprintf(buf, sizeof(buf), "#%d\n", fd);
            send_line(fd, buf);
            return;
        }

        // 要天气：weather → 立刻回缓存
        // 这一条同时也是"你是不是开发板"的判据：能问天气的只有那块板子
        if (strcmp(line, "weather") == 0)
        {
            conn_mark_board(fd);        // 板子不占 laoli/xiaomei 的名字位
            weather_request(fd);
            return;
        }

        // 剩下的都当聊天：to:目标:内容
        // 离线消息/群聊补发交给 chat 的后台线程去做（人一上线就推，不用等他先说话）
        handle_plain_chat(fd, line);
        return;
    }

    // 2) JSON：必须有 type 字段
    type = cJSON_GetObjectItem(root, "type");
    if (type == NULL || type->type != cJSON_String || type->valuestring == NULL)
    {
        cJSON_Delete(root);
        return;
    }

    user_name_by_fd(fd, me, sizeof(me));

    // ---- 登录 ----
    if (strcmp(type->valuestring, "login") == 0)
    {
        u = cJSON_GetObjectItem(root, "username");
        p = cJSON_GetObjectItem(root, "password");

        if (u && p && u->type == cJSON_String && p->type == cJSON_String &&
            u->valuestring && p->valuestring)
        {
            ok = user_check(u->valuestring, p->valuestring);
            if (ok)
            {
                user_bind_fd(u->valuestring, fd);
                conn_set_name(fd, u->valuestring);   // 登录过了就按账号名显示
                conn_login(fd);                      // 把账号名接上，名字位重排
            }

            printf("登录  用户=%-10s 密码=%-10s 结果=%s\n",
                   u->valuestring, p->valuestring, ok ? "通过" : "拒绝");
        }

        send_reply(fd, "login_ack", ok, ok ? "ok" : "user or password error");

        /* 登录成功 → 把这个账号的离线消息补发过去。
         * 必须放在 login_ack 之后：客户端要先读到这条 JSON 应答，才不会被
         * 后面那几行聊天消息顶掉（板子的 net_link_open 只等一条应答）。 */
        if (ok)
            offline_flush(fd, u->valuestring);
    }
    // ---- 注册 ----
    else if (strcmp(type->valuestring, "reg") == 0)
    {
        int r;

        u = cJSON_GetObjectItem(root, "username");
        p = cJSON_GetObjectItem(root, "password");

        if (u && p && u->type == cJSON_String && p->type == cJSON_String &&
            u->valuestring && p->valuestring)
        {
            r = user_add(u->valuestring, p->valuestring);   // 1 成功 / 0 重名 / -1 非法

            if (r == 1)
            {
                printf("注册  用户=%-10s 结果=成功（当前共 %d 个账号）\n",
                       u->valuestring, user_count());
                send_reply(fd, "reg_ack", 1, "ok");
            }
            else if (r == 0)
            {
                printf("注册  用户=%-10s 结果=重名，拒绝\n", u->valuestring);
                send_reply(fd, "reg_ack", 0, "exists");
            }
            else
            {
                printf("注册  用户=%-10s 结果=名字或密码非法\n", u->valuestring);
                send_reply(fd, "reg_ack", 0, "bad name");
            }
        }
        else
        {
            send_reply(fd, "reg_ack", 0, "bad request");
        }
    }
    // ---- 心跳 ----
    else if (strcmp(type->valuestring, "ping") == 0)
    {
        send_reply(fd, "pong", 1, "ok");
    }
    // ---- 老式私聊（按用户名转发）----
    else if (strcmp(type->valuestring, "chat_private") == 0)
    {
        cJSON *to   = cJSON_GetObjectItem(root, "to");
        cJSON *text = cJSON_GetObjectItem(root, "text");
        int    dfd;

        if (me[0] == '\0' || to == NULL || text == NULL ||
            to->type != cJSON_String || text->type != cJSON_String ||
            to->valuestring == NULL || text->valuestring == NULL)
        {
            send_reply(fd, "chat_fail", 0, "bad request");
        }
        else
        {
            dfd = user_fd_get(to->valuestring);
            if (dfd < 0)
            {
                send_reply(fd, "chat_fail", 0, "offline");
                printf("私聊  %s → %s：对方不在线\n", me, to->valuestring);
            }
            else
            {
                send_chat(dfd, "chat_private", me, text->valuestring);
                printf("私聊  %s → %s：%s\n", me, to->valuestring, text->valuestring);
            }
        }
    }
    // ---- 老式群聊 ----
    else if (strcmp(type->valuestring, "chat_group") == 0)
    {
        cJSON *text = cJSON_GetObjectItem(root, "text");
        int    fds[MAX_CONN];
        int    n = 0, i;
        user_t *t;

        if (me[0] == '\0' || text == NULL || text->type != cJSON_String ||
            text->valuestring == NULL)
        {
            send_reply(fd, "chat_fail", 0, "bad request");
        }
        else
        {
            // 锁里抄 fd，解锁后再发（不能在持锁时 send）
            pthread_mutex_lock(&g_lock);
            list_for_each_entry(t, &g_users, node)
            {
                if (t->fd > 0 && t->fd != fd && n < MAX_CONN)
                    fds[n++] = t->fd;
            }
            pthread_mutex_unlock(&g_lock);

            for (i = 0; i < n; i++)
                send_chat(fds[i], "chat_group", me, text->valuestring);

            printf("群聊  %s 说：%s → 转发给 %d 人\n", me, text->valuestring, n);
        }
    }
    // ---- 不认识的 type ----
    else
    {
        send_reply(fd, "error", 0, "unknown type");
    }

    cJSON_Delete(root);
}

#ifndef CHAT_CLIENT_H
#define CHAT_CLIENT_H

/* 聊天页的逻辑入口：在 ui_chat_screen_init() 末尾调用一次即可。
 * 内部会接管左侧 4 个按钮、发送按钮，并起一个 lv_timer 收服务器消息。 */
void chat_client_init(void);

/* 点右上角 close 离开聊天页时调用：
 * 把消息面板、输入框、发送键、键盘都藏回去，按钮高亮清掉，
 * 恢复到刚进聊天页那个"只剩左边 4 个按钮"的样子（历史记录还留着）。 */
void chat_client_reset(void);

/* 退出账号（回登录页）时调用：清运行状态，历史先留着（同账号再登能接着看） */
void chat_client_logout(void);

/* 登录成功后调一次：换账号就清空历史和陌生人名单，同账号保留 */
void chat_client_on_login(const char *user);

#endif

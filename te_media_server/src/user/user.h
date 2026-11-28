// user.h —— 账号表相关（登录、注册、按账号查 fd）
#ifndef USER_H
#define USER_H

#include "../app/app.h"

int  user_add(const char *name, const char *pwd);              // 0 重名 / 1 成功 / -1 非法
void user_load(void);                                          // 启动时从 accounts.txt 读回账号
void user_seed(void);                                           // 塞内置账号 zhang/123（不写文件）
int  user_check(const char *name, const char *pwd);            // 1 密码对 / 0 不对
void user_bind_fd(const char *name, int fd);                   // 登录成功后记住 fd
int  user_count(void);                                          // 账号总数（打日志用）
int  user_fd_get(const char *name);                             // 名字 → fd，-1 表示离线
int  user_name_by_fd(int fd, char *out, size_t len);            // fd → 名字
void user_unbind_fd(int fd);                                    // 断开时清 fd

#endif

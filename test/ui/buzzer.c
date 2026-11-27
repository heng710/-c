// buzzer.c —— 蜂鸣器：收到一条聊天消息响 0.5 秒
//
// 用 Linux sysfs 控制 GPIO，只在 LVGL 线程里被调用（聊天轮询的 lv_timer），
// 所以"响多久"交给 lv_timer 来关，绝对不能在这里 sleep，否则界面卡住。
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

#include "ui.h"          // 要用 lv_timer
#include "buzzer.h"

#define BUZZ_GPIO   "111"      // 蜂鸣器 GPIO 编号，改这一处即可
#define BUZZ_MS     300        // 响多久（毫秒）

static int         g_val_fd = -1;   // gpio111/value 的句柄，打开一次一直用
static lv_timer_t *g_off    = NULL; // 到点把电平拉低的定时器

// 往 sysfs 文件写一串字符（打开→写→关）
static void write_str(const char *path, const char *s)
{
    int fd = open(path, O_WRONLY);

    if (fd >= 0)
    {
        write(fd, s, strlen(s));
        close(fd);
    }
}

// 控制电平：1 响 / 0 停
static void buzz_ctrl(int on)
{
    if (g_val_fd >= 0)
        write(g_val_fd, on ? "1" : "0", 1);
}

// 定时器回调：拉低电平，然后自己暂停
static void off_cb(lv_timer_t *t)
{
    buzz_ctrl(0);
    lv_timer_pause(t);
}

// 初始化：导出 GPIO → 设输出 → 打开 value → 建关断定时器
void buzzer_init(void)
{
    char path[64];

    // 1. 导出 GPIO（已经导出过会失败，忽略就行）
    write_str("/sys/class/gpio/export", BUZZ_GPIO);

    // 2. 设为输出
    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%s/direction", BUZZ_GPIO);
    write_str(path, "out");

    // 3. 打开 value 并先拉低
    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%s/value", BUZZ_GPIO);
    g_val_fd = open(path, O_WRONLY);
    if (g_val_fd < 0)
        printf("[buzzer] 打不开 %s，蜂鸣器不可用\n", path);
    else
        buzz_ctrl(0);

    // 4. 关断定时器先建好，平时挂起
    g_off = lv_timer_create(off_cb, BUZZ_MS, NULL);
    lv_timer_pause(g_off);
}

// 响一声：拉高 + 定时 0.5 秒后自动拉低，函数立刻返回
void beep_once(void)
{
    if (g_val_fd < 0)
        return;

    buzz_ctrl(1);
    lv_timer_reset(g_off);
    lv_timer_resume(g_off);
}

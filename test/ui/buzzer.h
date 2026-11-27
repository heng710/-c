#ifndef BUZZER_H
#define BUZZER_H

void buzzer_init(void);   // 初始化 GPIO（上电时调一次）
void beep_once(void);     // 响 0.5 秒，不阻塞界面

#endif

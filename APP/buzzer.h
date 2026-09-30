#ifndef C03D_BUZZER_H
#define C03D_BUZZER_H /* 蜂鸣器头文件保护。 */
#include <stdint.h>
void buzzer_on(void); /* 本地持续打开，串口接口仅允许有时限鸣叫。 */
void buzzer_off(void);
void buzzer_task(void);
uint8_t Buzzer_SetDuration(uint32_t duration_ms); /* 0关闭，1..10000ms定时响；非阻塞。 */
uint8_t Buzzer_IsOn(void); /* GPIO命令状态，不是声音传感器反馈。 */
#endif

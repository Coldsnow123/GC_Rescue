#ifndef _BUZZER_H_
#define _BUZZER_H_ /* 头文件保护，防止重复包含。 */

#include "main.h"
#include <stdint.h>
#include <sys/types.h>


void buzzer_on(void);
void buzzer_off(void);
void buzzer_task(void);
void buzzer_blink(uint32_t gap);
//gap为间隔时间



#endif // _BUZZER_H_
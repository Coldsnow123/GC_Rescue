#ifndef _SCHEDULER_H_
#define _SCHEDULER_H_ /* 头文件保护，防止重复包含。 */

#include "bsp_system.h"
void scheduler_init(void);
void scheduler_run(void);
#endif // _SCHEDULER_H_
#ifndef BSP_MOTOR_H
#define BSP_MOTOR_H /* 头文件保护，防止重复包含。 */
#include "bsp_system.h"
/* 底层带方向千分比；正负号保留给速度环，直接PWM接口只接受0..1000。 */
#define MOTOR_DUTY_MAX 1000.0f /* PWM按千分比表示；1000=100%，也用于换算CCR。 */


typedef enum {MOTORA=0,MOTORB=1} MOTOR_ID ;

void motor_init (void);

void motor_set(MOTOR_ID motor, float duty);

void motor_stop(void);//停止


#endif

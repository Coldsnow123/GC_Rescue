#ifndef BSP_MOTOR_H
#define BSP_MOTOR_H /* 头文件保护，防止重复包含。 */
#include "bsp_system.h"
/* 底层带方向千分比；正负号保留给速度环，直接PWM接口只接受0..1000。 */
#define MOTOR_DUTY_MAX 1000.0f /* PWM按千分比表示；1000=100%，也用于换算CCR。 */


typedef enum {MOTORA=0,MOTORB=1} MOTOR_ID ;

/* 普通停车默认短时制动；静止时可通过DAP置0，对比滑行距离。重启恢复开启。 */
extern volatile uint8_t motor_stop_brake_enabled;

void motor_init (void);

void motor_set(MOTOR_ID motor, float duty);

/* 运行->零输出触发短制动；TIM4每5ms重复调用负责到时释放，不会重复续期。 */
void motor_stop(void);
/* 计算/传感器故障：立即00并清除制动历史，不受制动开关影响。 */
void motor_coast(void);
/* 单轮撤销驱动；速度目标非零但PI输出恰好为0时用，避免误认为停车。 */
void motor_release(MOTOR_ID motor);


#endif

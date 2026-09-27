#ifndef _SPEED_PI_H_
#define _SPEED_PI_H_
#include "bsp_system.h"
#include "motor_config.h"
#define SPEED_PI_COMMAND_TIMEOUT_MS MOTOR_COMMAND_TIMEOUT_MS
/* 保持原速度环的归一化输出上限；独立于直接PWM支持的100%。 */
#define SPEED_PI_OUTPUT_LIMIT MOTOR_SPEED_PWM_LIMIT
typedef struct {
    float kp, ki; /* ki 是每个 5 ms 周期的离散积分系数。 */
    float error_last, output, output_limit;
} SpeedPI;
/* PI数学在speed_pi.c；下面的控制API在motor_control.c，保持原调用接口。 */
void SpeedPI_Reset(SpeedPI *pi);
void SpeedPI_Init(SpeedPI *pi, float kp, float ki, float limit);
/* 内部运算溢出返回NAN；控制层必须撤销两轮输出并锁止。 */
float SpeedPI_Update(SpeedPI *pi, float target_rpm, float measured_rpm);
void SpeedPI_ControlInit(void);
void SpeedPI_SetTarget(float target_a_rpm, float target_b_rpm);
uint8_t SpeedPI_TrySetTarget(float target_a_rpm, float target_b_rpm);
/* 直接PWM：float千分比[0,1000]，500.5=50.05%，原正向；需RUN和周期刷新。 */
uint8_t SpeedPI_TrySetPwm(float duty_a, float duty_b);
uint8_t SpeedPI_TrySetTargetUntil(float target_a_rpm,float target_b_rpm,uint32_t valid_until);
uint8_t SpeedPI_TrySetPwmUntil(float duty_a,float duty_b,uint32_t valid_until);
enum { DISTANCE_ACCEPTED, DISTANCE_NOT_ARMED, DISTANCE_BAD_ARGUMENT, DISTANCE_STALE };
uint8_t SpeedPI_TrySetDistanceUntil(uint32_t task_id, float a_m, float b_m,
                                   float max_rpm, uint32_t valid_until);
uint8_t SpeedPI_IsPositionMode(void);
uint8_t SpeedPI_PositionDone(void);
void SpeedPI_DisarmTimeout(void);
uint8_t SpeedPI_TryEnableUntil(uint32_t valid_until);
uint8_t SpeedPI_CommandExpired(void);
uint8_t SpeedPI_IsPwmMode(void);
void SpeedPI_GetTarget(float *target_a_rpm, float *target_b_rpm);
void SpeedPI_SetGains(float kp, float ki);
void SpeedPI_SetEnabled(uint8_t enabled);
uint8_t SpeedPI_IsEnabled(void);
uint8_t SpeedPI_HasTimedOut(void);
void SpeedPI_ControlTick(void);
#endif

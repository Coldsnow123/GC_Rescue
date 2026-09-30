#ifndef _SPEED_PI_H_
#define _SPEED_PI_H_ /* 头文件保护，防止重复包含。 */
#include "bsp_system.h"
#include "motor_config.h"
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
/* 主循环发布航向快照，TIM4不访问I2C。 */
void SpeedPI_UpdateYaw(float yaw_deg, float rate_dps, uint8_t valid);
uint8_t SpeedPI_YawReady(void);
uint32_t SpeedPI_YawAgeMs(void);
enum { HEADING_ACCEPTED, HEADING_NOT_ARMED, HEADING_BAD_ARGUMENT, HEADING_STALE, HEADING_NO_SENSOR };
uint8_t SpeedPI_TrySetHeadingUntil(uint32_t task_id, float angle_deg, float max_rpm,
                                  uint32_t relative, uint32_t valid_until);
uint8_t SpeedPI_SetHeadingGains(float kp, float kd);
void SpeedPI_GetHeadingTelemetry(float values[4]); /* 目标°、误差°、状态0/1/2、任务号低16位。 */
void SpeedPI_GetHeadingGains(float *kp, float *kd);
uint8_t SpeedPI_IsHeadingMode(void);
uint8_t SpeedPI_HeadingDone(void);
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

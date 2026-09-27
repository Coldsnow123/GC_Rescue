#ifndef BSP_ENCODER_H
#define BSP_ENCODER_H /* 头文件保护，防止重复包含。 */
#include <stdint.h>
#include "motor_config.h"

typedef struct {
    int32_t count;   /* 带方向累计计数，到int32边界饱和，不产生有符号溢出。 */
    float speed_rpm; /* 输出轴转速，最近20ms滑动平均。 */
} Encoder_data;

extern volatile Encoder_data enc_a, enc_b;
/* 只在启动时或已停车后调用；重置累计里程和测速窗。 */
void encoder_init(void);
void Encoder_update(void);
uint8_t Encoder_IsReady(void);
uint32_t Encoder_GetCountsPerTurn(uint8_t wheel); /* 0=A、1=B；无效返回0。 */
float Encoder_GetDistanceM(uint8_t wheel);       /* 单轮带符号里程，非车体定位。 */
float Encoder_RpmToMps(float rpm);
#endif

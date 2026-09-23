#ifndef TEST_TIM_H
#define TEST_TIM_H
#include "main.h"
/* 原生测试用寄存器替身；验证真实电机驱动的映射，不模拟PWM电气时序。 */
typedef struct {
    uint32_t arr;
    uint32_t compare[2];
    uint32_t started;
} TIM_HandleTypeDef;
#define TIM_CHANNEL_1 0U
#define TIM_CHANNEL_2 1U
#define __HAL_TIM_GET_AUTORELOAD(handle) ((handle)->arr)
#define __HAL_TIM_SET_COMPARE(handle, channel, value) ((handle)->compare[channel] = (value))
HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *handle, uint32_t channel);
#endif

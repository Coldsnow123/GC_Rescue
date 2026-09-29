#ifndef TEST_TIM_H
#define TEST_TIM_H
#include "main.h"
/* 原生测试用寄存器替身；验证真实电机驱动的映射，不模拟PWM电气时序。 */
typedef struct { uint32_t SMCR; } TIM_TypeDef;
typedef struct {
    TIM_TypeDef *Instance;
    uint32_t counter;
    uint32_t arr;
    uint32_t compare[4];
    uint32_t started;
} TIM_HandleTypeDef;
#define TIM_SMCR_SMS 7U
#define TIM_ENCODERMODE_TI1 1U
#define TIM_ENCODERMODE_TI2 2U
#define TIM_ENCODERMODE_TI12 3U
#define TIM_CHANNEL_ALL 3U
#define __HAL_TIM_SET_COUNTER(h,v) ((h)->counter = (v))
#define __HAL_TIM_GET_COUNTER(h) ((h)->counter)
extern TIM_HandleTypeDef htim2, htim5, htim12;
HAL_StatusTypeDef HAL_TIM_Encoder_Stop(TIM_HandleTypeDef *h, uint32_t channel);
HAL_StatusTypeDef HAL_TIM_Encoder_Start(TIM_HandleTypeDef *h, uint32_t channel);
#define TIM_CHANNEL_1 0U
#define TIM_CHANNEL_2 1U
#define TIM_CHANNEL_3 2U
#define TIM_CHANNEL_4 3U
#define __HAL_TIM_GET_AUTORELOAD(handle) ((handle)->arr)
#define __HAL_TIM_SET_COMPARE(handle, channel, value) ((handle)->compare[channel] = (value))
HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *handle, uint32_t channel);
HAL_StatusTypeDef HAL_TIM_PWM_Stop(TIM_HandleTypeDef *handle, uint32_t channel);
#define TIM_EVENTSOURCE_UPDATE 1U
HAL_StatusTypeDef HAL_TIM_GenerateEvent(TIM_HandleTypeDef *handle, uint32_t event);
#endif

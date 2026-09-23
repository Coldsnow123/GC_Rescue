#include "bsp_encoder.h"
#include "stm32f4xx_hal_tim.h"
#include "tim.h"
#include <stdint.h>

Encoder_data enc_a,enc_b;

void encoder_init()
{


    __HAL_TIM_SET_COUNTER(&htim2, 0);
    __HAL_TIM_SET_COUNTER(&htim3, 0);

    HAL_TIM_Encoder_Start(&htim2, TIM_CHANNEL_ALL);
     HAL_TIM_Encoder_Start(&htim3, TIM_CHANNEL_ALL);
}

void Encoder_update()
{
    static uint16_t last_a,last_b;
    uint16_t now_a=__HAL_TIM_GET_COUNTER(&htim2);
    uint16_t now_b=__HAL_TIM_GET_COUNTER(&htim3);

    uint16_t delta_a =(uint16_t)(now_a-last_a);
     uint16_t delta_b =(uint16_t)(now_b-last_b);
     const float rpm_per_count = 60.0f / (ENCODER_CPR * CONTORL_PERIOD);

        enc_a.count += delta_a;  enc_b.count += delta_b;
    enc_a.speed_rpm = delta_a * rpm_per_count;  // 输出轴 rpm
    enc_b.speed_rpm = delta_b * rpm_per_count;
    last_a = now_a;  last_b = now_b;
}

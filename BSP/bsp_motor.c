#include "bsp_motor.h"
#include <math.h>
#include "motor_config.h"

extern TIM_HandleTypeDef htim9, htim10, htim11;

/* 最后一步才转换为CCR整数，保留输入小数。当前ARR=16799，
 * 500.0对应8400，1000.0对应16800（PWM1满占空比）。 */
static uint32_t Motor_Compare(TIM_HandleTypeDef *timer, float magnitude)
{
    uint32_t period = __HAL_TIM_GET_AUTORELOAD(timer) + 1U;
    uint32_t compare = (uint32_t)((float)period * magnitude / MOTOR_DUTY_SCALE);
    /* TIM9/10/11的CCR为16位；ARR=65535时无法用CCR=65536表达满占空比。 */
    return compare > 65535U ? 65535U : compare;
}

void motor_init(void)
{
    HAL_TIM_PWM_Start(&htim9,  TIM_CHANNEL_1);
    HAL_TIM_PWM_Start(&htim9,  TIM_CHANNEL_2);
    HAL_TIM_PWM_Start(&htim10, TIM_CHANNEL_1);
    HAL_TIM_PWM_Start(&htim11, TIM_CHANNEL_1);

    motor_stop();
}

void motor_set(MOTOR_ID motor, float duty)
{
    if (motor != MOTORA && motor != MOTORB) { return; }
    duty *= motor == MOTORA ? MOTOR_A_DIRECTION : MOTOR_B_DIRECTION;
    if (!isfinite(duty)) { duty = 0.0f; }
    if (duty >  MOTOR_DUTY_MAX) duty =  MOTOR_DUTY_MAX;
    if (duty < -MOTOR_DUTY_MAX) duty = -MOTOR_DUTY_MAX;

    if (motor == MOTORA) {
        if (duty >= 0) {
            __HAL_TIM_SET_COMPARE(&htim11, TIM_CHANNEL_1, 0);
            __HAL_TIM_SET_COMPARE(&htim10, TIM_CHANNEL_1, Motor_Compare(&htim10, duty));
        } else {
            __HAL_TIM_SET_COMPARE(&htim10, TIM_CHANNEL_1, 0);
            __HAL_TIM_SET_COMPARE(&htim11, TIM_CHANNEL_1, Motor_Compare(&htim11, -duty));
        }
    } else {  // MOTORB
        if (duty >= 0) {
            __HAL_TIM_SET_COMPARE(&htim9, TIM_CHANNEL_2, 0);
            __HAL_TIM_SET_COMPARE(&htim9, TIM_CHANNEL_1, Motor_Compare(&htim9, duty));
        } else {
            __HAL_TIM_SET_COMPARE(&htim9, TIM_CHANNEL_1, 0);
            __HAL_TIM_SET_COMPARE(&htim9, TIM_CHANNEL_2, Motor_Compare(&htim9, -duty));
        }
    }
}

void motor_stop(void)
{
    motor_set(MOTORA, 0);
    motor_set(MOTORB, 0);
}

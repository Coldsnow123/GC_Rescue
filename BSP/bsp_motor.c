#include "bsp_motor.h"
#include <math.h>
#include "motor_config.h"

/* 逻辑B轮接MOTOR D：PE14/CH4=IN1，PE13/CH3=IN2。
 * 按IN1/IN2映射保持原B接口的端子极性，不能直接按通道编号平移。 */
extern TIM_HandleTypeDef htim1, htim10, htim11;
volatile uint8_t motor_stop_brake_enabled = 1U;
static uint8_t was_driven[2], braking[2];
static uint32_t brake_started[2];

/* 最后一步才转换为CCR整数，保留输入小数。当前ARR=16799，
 * 500.0对应8400，1000.0对应16800（PWM1满占空比）。 */
static uint32_t Motor_Compare(TIM_HandleTypeDef *timer, float magnitude)
{
    uint32_t period = __HAL_TIM_GET_AUTORELOAD(timer) + 1U;
    uint32_t compare = (uint32_t)((float)period * magnitude / MOTOR_DUTY_MAX);
    /* TIM1/10/11的CCR为16位；ARR=65535时无法用CCR=65536表达满占空比。 */
    return compare > 65535U ? 65535U : compare;
}

void motor_init(void)
{
    motor_stop_brake_enabled = 1U;
    was_driven[0] = was_driven[1] = 0U;
    braking[0] = braking[1] = 0U;
    HAL_TIM_PWM_Start(&htim1,  TIM_CHANNEL_4);
    HAL_TIM_PWM_Start(&htim1,  TIM_CHANNEL_3);
    HAL_TIM_PWM_Start(&htim10, TIM_CHANNEL_1);
    HAL_TIM_PWM_Start(&htim11, TIM_CHANNEL_1);

    motor_stop();
}

void motor_set(MOTOR_ID motor, float duty)
{
    if (motor != MOTORA && motor != MOTORB) { return; }
    duty *= motor == MOTORA ? MOTOR_A_DIRECTION : MOTOR_B_DIRECTION;
    if (!isfinite(duty)) {
        duty = 0.0f;
        was_driven[motor] = braking[motor] = 0U;
    }
    if (duty >  MOTOR_DUTY_MAX) duty =  MOTOR_DUTY_MAX;
    if (duty < -MOTOR_DUTY_MAX) duty = -MOTOR_DUTY_MAX;

    if (duty == 0.0f) {
        uint32_t now = HAL_GetTick();
        if (!motor_stop_brake_enabled) { braking[motor] = 0U; }
        else if (was_driven[motor]) {
            braking[motor] = 1U;
            brake_started[motor] = now;
        }
        was_driven[motor] = 0U;
        if (braking[motor] &&
            (uint32_t)(now-brake_started[motor]) >= MOTOR_STOP_BRAKE_MAX_MS) {
            braking[motor] = 0U;
        }
        if (motor == MOTORA) {
            __HAL_TIM_SET_COMPARE(&htim10, TIM_CHANNEL_1,
                                  braking[motor] ? Motor_Compare(&htim10, MOTOR_DUTY_MAX) : 0U);
            __HAL_TIM_SET_COMPARE(&htim11, TIM_CHANNEL_1,
                                  braking[motor] ? Motor_Compare(&htim11, MOTOR_DUTY_MAX) : 0U);
        } else {
            __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_4,
                                  braking[motor] ? Motor_Compare(&htim1, MOTOR_DUTY_MAX) : 0U);
            __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_3,
                                  braking[motor] ? Motor_Compare(&htim1, MOTOR_DUTY_MAX) : 0U);
        }
        return;
    }
    braking[motor] = 0U;
    was_driven[motor] = 1U;

#if MOTOR_PWM_SLOW_DECAY
    /* AT8236手册第5页：11为刹车续流，10/01为驱动。
     * 正方向端恒高，另一端输出(1-D)占空比，实际驱动时间仍为D。
     * A: 正方向PB8=IN2，PB9=IN1；逻辑B(MOTOR D): 正方向PE14=IN1，PE13=IN2。
     * 不能把D直接写给另一端，否则用户占空比会反转。 */
    float brake = MOTOR_DUTY_MAX - fabsf(duty);
    if (motor == MOTORA) {
        if (duty > 0.0f) {
            __HAL_TIM_SET_COMPARE(&htim10, TIM_CHANNEL_1, Motor_Compare(&htim10, MOTOR_DUTY_MAX));
            __HAL_TIM_SET_COMPARE(&htim11, TIM_CHANNEL_1, Motor_Compare(&htim11, brake));
        } else {
            __HAL_TIM_SET_COMPARE(&htim11, TIM_CHANNEL_1, Motor_Compare(&htim11, MOTOR_DUTY_MAX));
            __HAL_TIM_SET_COMPARE(&htim10, TIM_CHANNEL_1, Motor_Compare(&htim10, brake));
        }
    } else {
        if (duty > 0.0f) {
            __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_4, Motor_Compare(&htim1, MOTOR_DUTY_MAX));
            __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_3, Motor_Compare(&htim1, brake));
        } else {
            __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_3, Motor_Compare(&htim1, MOTOR_DUTY_MAX));
            __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_4, Motor_Compare(&htim1, brake));
        }
    }
#else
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
            __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_3, 0);
            __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_4, Motor_Compare(&htim1, duty));
        } else {
            __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_4, 0);
            __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_3, Motor_Compare(&htim1, -duty));
        }
    }
#endif
}

void motor_stop(void)
{
    motor_set(MOTORA, 0);
    motor_set(MOTORB, 0);
}

void motor_release(MOTOR_ID motor)
{
    if (motor != MOTORA && motor != MOTORB) { return; }
    uint8_t moving = was_driven[motor] || braking[motor];
    was_driven[motor] = braking[motor] = 0U;
    motor_set(motor, 0.0f);
    was_driven[motor] = moving; /* 保留运动历史：下一次真正STOP仍需制动。 */
}

void motor_coast(void)
{
    motor_release(MOTORA);
    motor_release(MOTORB);
    was_driven[0] = was_driven[1] = 0U;
}

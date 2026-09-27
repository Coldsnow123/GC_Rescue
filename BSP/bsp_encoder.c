#include "bsp_encoder.h"
#include "tim.h"
#include <limits.h>
#include <string.h>

volatile Encoder_data enc_a, enc_b;
typedef struct {
    uint16_t previous_count;
    int32_t deltas[ENCODER_SPEED_WINDOW];
    int32_t sum;
    uint8_t index, samples;
    uint32_t counts_per_turn;
} EncoderState;
static EncoderState state_a, state_b;
static uint8_t ready;

static uint32_t CountsPerTurn(TIM_HandleTypeDef *timer)
{
    uint32_t mode = timer->Instance->SMCR & TIM_SMCR_SMS;
    uint32_t multiplier;
    if (mode == TIM_ENCODERMODE_TI12) {
        multiplier = 4U;
    } else if (mode == TIM_ENCODERMODE_TI1 || mode == TIM_ENCODERMODE_TI2) {
        multiplier = 2U;
    } else {
        return 0U;
    }
    return MOTOR_ENCODER_PPR * MOTOR_GEAR_RATIO * multiplier;
}

void encoder_init(void)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    ready = 0U;
    /* HAL启动忙通道会返回错误；重初始化先停计数器再清零。 */
    HAL_TIM_Encoder_Stop(&htim2, TIM_CHANNEL_ALL);
    HAL_TIM_Encoder_Stop(&htim5, TIM_CHANNEL_ALL);
    memset(&state_a, 0, sizeof(state_a));
    memset(&state_b, 0, sizeof(state_b));
    enc_a.count = enc_b.count = 0;
    enc_a.speed_rpm = enc_b.speed_rpm = 0.0f;
    state_a.counts_per_turn = CountsPerTurn(&htim2);
    state_b.counts_per_turn = CountsPerTurn(&htim5);
    __HAL_TIM_SET_COUNTER(&htim2, 0U);
    __HAL_TIM_SET_COUNTER(&htim5, 0U);
    if (state_a.counts_per_turn == 0U || state_b.counts_per_turn == 0U ||
        (__HAL_TIM_GET_AUTORELOAD(&htim2) & 0xFFFFU) != 0xFFFFU ||
        (__HAL_TIM_GET_AUTORELOAD(&htim5) & 0xFFFFU) != 0xFFFFU) {
        if (mask == 0U) { __enable_irq(); }
        return;
    }
    HAL_StatusTypeDef a = HAL_TIM_Encoder_Start(&htim2, TIM_CHANNEL_ALL);
    HAL_StatusTypeDef b = HAL_TIM_Encoder_Start(&htim5, TIM_CHANNEL_ALL);
    ready = (a == HAL_OK && b == HAL_OK);
    if (!ready) {
        HAL_TIM_Encoder_Stop(&htim2, TIM_CHANNEL_ALL);
        HAL_TIM_Encoder_Stop(&htim5, TIM_CHANNEL_ALL);
    }
    if (mask == 0U) { __enable_irq(); }
}

static void UpdateWheel(EncoderState *state, volatile Encoder_data *wheel,
                        uint16_t counter, int direction)
{
    /* 模65536差分适用于TIM2/TIM5的低16位；每5ms位移须小于32768计数。 */
    uint16_t difference = (uint16_t)(counter - state->previous_count);
    int32_t delta = difference < 32768U ? (int32_t)difference : (int32_t)difference - 65536;
    state->previous_count = counter;
    delta *= direction;
    int64_t total = (int64_t)wheel->count + delta;
    wheel->count = total > INT32_MAX ? INT32_MAX : total < INT32_MIN ? INT32_MIN : (int32_t)total;

    state->sum -= state->deltas[state->index];
    state->deltas[state->index] = delta;
    state->sum += delta;
    state->index = (uint8_t)((state->index + 1U) % ENCODER_SPEED_WINDOW);
    if (state->samples < ENCODER_SPEED_WINDOW) { ++state->samples; }
    float elapsed_s = (float)state->samples * MOTOR_CONTROL_PERIOD_S;
    wheel->speed_rpm = (float)state->sum * 60.0f / ((float)state->counts_per_turn * elapsed_s);
}

void Encoder_update(void)
{
    if (!ready) { return; }
    UpdateWheel(&state_a, &enc_a, (uint16_t)__HAL_TIM_GET_COUNTER(&htim2), ENCODER_A_DIRECTION);
    UpdateWheel(&state_b, &enc_b, (uint16_t)__HAL_TIM_GET_COUNTER(&htim5), ENCODER_B_DIRECTION);
}
uint8_t Encoder_IsReady(void) { return ready; }
uint32_t Encoder_GetCountsPerTurn(uint8_t wheel)
{
    return wheel == 0U ? state_a.counts_per_turn : wheel == 1U ? state_b.counts_per_turn : 0U;
}
float Encoder_GetDistanceM(uint8_t wheel)
{
    uint32_t cpr = Encoder_GetCountsPerTurn(wheel);
    if (!ready || cpr == 0U) { return 0.0f; }
    int32_t count = wheel == 0U ? enc_a.count : enc_b.count;
    return (float)count * WHEEL_CIRCUMFERENCE_M / (float)cpr;
}
float Encoder_RpmToMps(float rpm)
{
    return rpm * WHEEL_CIRCUMFERENCE_M / 60.0f;
}

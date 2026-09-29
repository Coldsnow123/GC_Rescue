#include "duoji.h"
#include "tim.h"
#include <math.h>
#include <stddef.h>

/* 两只均为180°版DS3115：500～2500us，1500us中位，TIM12每格1us。 */
static const uint32_t channels[2] = {TIM_CHANNEL_2, TIM_CHANNEL_1};
static const float initial[2] = {DUOJI1_INIT_ANGLE_DEG, DUOJI2_INIT_ANGLE_DEG};
static const float raised[2] = {DUOJI1_UP_ANGLE_DEG, DUOJI2_UP_ANGLE_DEG};
static const float lowered[2] = {DUOJI1_DOWN_ANGLE_DEG, DUOJI2_DOWN_ANGLE_DEG};
static Duoji_State states[2];
static uint8_t ready;
static uint8_t init_waiting;
static uint32_t init_tick;

static uint8_t ValidAngle(float angle)
{
    return isfinite(angle) && angle >= 0.0f && angle <= 180.0f;
}

static void WriteAngle(unsigned index, float angle, uint8_t action)
{
    uint16_t pulse = (uint16_t)(500.0f + angle * (2000.0f / 180.0f) + 0.5f);
    __HAL_TIM_SET_COMPARE(&htim12, channels[index], pulse);
    states[index].angle_deg = (pulse - 500U) * (180.0f / 2000.0f);
    states[index].pulse_us = pulse;
    states[index].action = action;
}

uint8_t Duoji_Init(void)
{
    ready = 0U;
    init_waiting = 0U;
    HAL_TIM_PWM_Stop(&htim12, channels[0]);
    HAL_TIM_PWM_Stop(&htim12, channels[1]);
    for (unsigned i = 0; i < 2; ++i) {
        if (!ValidAngle(initial[i]) || !ValidAngle(raised[i]) || !ValidAngle(lowered[i])) { return 0U; }
    }
    /* 先写好两路初始角度，再启动输出；归中命令仍固定为90°。 */
    for (unsigned i = 0; i < 2; ++i) {
        WriteAngle(i, initial[i], initial[i] == 90.0f ? DUOJI_CENTER : DUOJI_ANGLE);
    }
    if (DUOJI1_INIT_DELAY_MS != 0U) {
        /* PWM1比较值0：PB15保持低电平，不先向摄像头发送位置脉冲。 */
        __HAL_TIM_SET_COMPARE(&htim12, channels[0], 0U);
    }
    /* CubeMX启用CCR预装载，强制装载初值，避免第一周期仍输出旧的1500us。 */
    if (HAL_TIM_GenerateEvent(&htim12, TIM_EVENTSOURCE_UPDATE) != HAL_OK) { return 0U; }
    for (unsigned i = 0; i < 2; ++i) {
        if (HAL_TIM_PWM_Start(&htim12, channels[i]) != HAL_OK) {
            HAL_TIM_PWM_Stop(&htim12, channels[0]);
            HAL_TIM_PWM_Stop(&htim12, channels[1]);
            return 0U;
        }
    }
    ready = 1U;
    init_tick = HAL_GetTick();
    init_waiting = DUOJI1_INIT_DELAY_MS != 0U;
    return 1U;
}

void Duoji_Process(void)
{
    if (!ready || !init_waiting) { return; }
    if ((uint32_t)(HAL_GetTick() - init_tick) < DUOJI1_INIT_DELAY_MS) { return; }
    /* 仅写CCR预装载，在下个PWM周期输出完整脉冲，不重置共用定时器。 */
    __HAL_TIM_SET_COMPARE(&htim12, channels[0], states[0].pulse_us);
    init_waiting = 0U;
}

uint8_t Duoji_Apply(uint8_t id, uint8_t action, float angle_deg)
{
    if (!ready || id < 1U || id > 2U || action > DUOJI_CENTER || !isfinite(angle_deg)) { return 0U; }
    if (id == 1U && init_waiting) { return 0U; } /* 不让串口命令提前启动或覆盖初始化目标。 */
    unsigned index = id - 1U;
    if (action != DUOJI_ANGLE && angle_deg != 0.0f) { return 0U; }
    switch (action) {
    case DUOJI_UP: angle_deg = raised[index]; break;
    case DUOJI_DOWN: angle_deg = lowered[index]; break;
    case DUOJI_CENTER: angle_deg = 90.0f; break;
    default: break;
    }
    if (!ValidAngle(angle_deg)) { return 0U; }
    WriteAngle(index, angle_deg, action);
    return 1U;
}

uint8_t Duoji_SetAngle(uint8_t id, float angle_deg)
{
    return Duoji_Apply(id, DUOJI_ANGLE, angle_deg);
}

const Duoji_State *Duoji_GetState(uint8_t id)
{
    return id >= 1U && id <= 2U ? &states[id - 1U] : NULL;
}

float Duoji_GetMaxAngle(uint8_t id)
{
    return id >= 1U && id <= 2U ? 180.0f : 0.0f;
}

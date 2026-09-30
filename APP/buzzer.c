#include "buzzer.h"
#include "main.h"
static uint8_t on, timed;
static uint32_t started_ms, duration_ms;
void buzzer_on(void)
{
    HAL_GPIO_WritePin(BUZ_GPIO_Port, BUZ_Pin, GPIO_PIN_SET);
    on = 1U; timed = 0U;
}
void buzzer_off(void)
{
    HAL_GPIO_WritePin(BUZ_GPIO_Port, BUZ_Pin, GPIO_PIN_RESET);
    on = 0U; timed = 0U;
}
uint8_t Buzzer_SetDuration(uint32_t ms)
{
    if (ms > 10000U) { return 0U; }
    if (ms == 0U) { buzzer_off(); return 1U; }
    buzzer_on(); started_ms = HAL_GetTick(); duration_ms = ms; timed = 1U;
    return 1U;
}
uint8_t Buzzer_IsOn(void) { return on; }
void buzzer_task(void)
{
    if (timed && (uint32_t)(HAL_GetTick()-started_ms) >= duration_ms) { buzzer_off(); }
}

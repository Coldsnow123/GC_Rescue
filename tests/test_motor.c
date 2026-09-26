#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include "bsp_motor.h"

TIM_HandleTypeDef htim9, htim10, htim11;

HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *handle, uint32_t channel)
{
    handle->started |= 1U << channel;
    return HAL_OK;
}

static void check_outputs(uint32_t a_forward, uint32_t a_reverse,
                          uint32_t b_forward, uint32_t b_reverse)
{
    assert(htim10.compare[0] == a_forward);
    assert(htim11.compare[0] == a_reverse);
    assert(htim9.compare[0] == b_forward);
    assert(htim9.compare[1] == b_reverse);
}

int main(void)
{
    htim9.arr = htim10.arr = htim11.arr = 999;
    motor_init();
    assert(htim9.started == 3 && htim10.started == 1 && htim11.started == 1);
    check_outputs(0, 0, 0, 0);
    motor_set(MOTORA, 500); motor_set(MOTORB, -200);
    check_outputs(500, 0, 0, 200);
    motor_set(MOTORA, -999); motor_set(MOTORB, 999);
    check_outputs(0, 999, 999, 0);

    /* 10kHz: 168MHz / (PSC+1=1) / (ARR+1=16800)。 */
    htim9.arr = htim10.arr = htim11.arr = 16799;
    motor_set(MOTORA, 500); motor_set(MOTORB, -200);
    check_outputs(8400, 0, 0, 3360);
    motor_set(MOTORA, 500.5f); motor_set(MOTORB, 250.25f);
    check_outputs(8408, 0, 4204, 0);
    motor_set(MOTORA, 0.125f); motor_set(MOTORB, 0.5f);
    check_outputs(2, 0, 8, 0);
    motor_set(MOTORA, 1000.0f); motor_set(MOTORB, 1000.0f);
    check_outputs(16800, 0, 16800, 0);
    motor_set(MOTORA, -1000.0f); motor_set(MOTORB, -1000.0f);
    check_outputs(0, 16800, 0, 16800);
    motor_set(MOTORA, NAN); motor_set(MOTORB, INFINITY);
    check_outputs(0, 0, 0, 0);
    motor_set(MOTORA, -500); motor_set(MOTORB, 200);
    check_outputs(0, 8400, 3360, 0);
    motor_set(MOTORA, 999); motor_set(MOTORB, -999);
    check_outputs(16783, 0, 0, 16783);
    motor_set(MOTORA, INT_MIN); motor_set(MOTORB, INT_MAX);
    check_outputs(0, 16800, 16800, 0);
    motor_set(MOTORA, 1); motor_set(MOTORB, -1);
    check_outputs(16, 0, 0, 16);
    motor_set((MOTOR_ID)2, 500);
    check_outputs(16, 0, 0, 16);
    motor_stop(); check_outputs(0, 0, 0, 0);

    /* 每路读取自己的ARR，避免把TIM10周期错误套给TIM11/TIM9。 */
    htim9.arr = 1999; htim10.arr = 999; htim11.arr = 16799;
    motor_set(MOTORA, 500); motor_set(MOTORB, 500);
    check_outputs(500, 0, 1000, 0);
    motor_set(MOTORA, -500); motor_set(MOTORB, -500);
    check_outputs(0, 8400, 0, 1000);
    htim9.arr = 65535; motor_set(MOTORB, INT_MAX);
    assert(htim9.compare[0] == 65535 && htim9.compare[1] == 0);
    motor_stop(); check_outputs(0, 0, 0, 0);
    puts("PASS: real motor driver float scaling, fractions, 100% duty at ARR=16799, finite checks, reverse PI mapping and 16-bit CCR guard");
    return 0;
}

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "inertial_nav.h"
#include "bsp_encoder.h"

volatile Encoder_data enc_a, enc_b;
static float left_distance;
static float right_distance;
static uint8_t encoder_ready = 1U;

uint8_t Encoder_IsReady(void) { return encoder_ready; }
float Encoder_GetDistanceM(uint8_t wheel)
{
    return wheel == 0U ? left_distance : right_distance;
}

int main(void)
{
    InertialNav_Init();

    InertialNav_Update(0, 0, 1, 0, 0, 90, 0, 0, 0.01f);
    assert(InertialNav_GetYaw() > 0.88f && InertialNav_GetYaw() < 0.90f);
    InertialNav_Init();

    left_distance = -0.068722f;
    right_distance = 0.068722f;
    for (unsigned i = 0; i < 500U; ++i) {
        InertialNav_Update(0, 0, 1, 0, 0, 0, 0, 0, 0.005f);
    }
    assert(InertialNav_GetYaw() > 40.0f && InertialNav_GetYaw() < 42.0f);

    left_distance = 0.0f;
    right_distance = 0.0f;
    InertialNav_Init();
    for (unsigned i = 0; i < 1000U; ++i) {
        InertialNav_Update(0, 0, 1, 0, 0, 10, 0, 0, 0.005f);
    }
    assert(InertialNav_GetYaw() > 9.0f && InertialNav_GetYaw() < 10.5f);

    InertialNav_Init();
    left_distance = -0.068722f;
    right_distance = 0.068722f;
    InertialNav_Update(0, 0, 2, 0, 0, 0, 0, 0, 0.005f);
    assert(fabsf(InertialNav_GetYaw()) < 0.001f);

    encoder_ready = 0U;
    InertialNav_Init();
    InertialNav_Update(0, 0, 1, 0, 0, 0, 0, 0, 0.01f);
    assert(fabsf(InertialNav_GetYaw()) < 0.001f);
    InertialNav_Update(0,0,1,0,0,INFINITY,0,0,.005f);
    assert(!isfinite(InertialNav_GetYaw())); /* 非有限输入必须返回，不能卡在角度while循环。 */
    puts("PASS: yaw gyro sign/dt, differential wheel sign, slow encoder correction, gyro-only fallback");
}

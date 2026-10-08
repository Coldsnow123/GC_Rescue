#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include "speed_pi.h"

TIM_HandleTypeDef htim1, htim10, htim11;
volatile Encoder_data enc_a, enc_b;
static uint32_t tick;
static uint8_t encoder_ready = 1U;
uint32_t HAL_GetTick(void) { return tick; }
void Encoder_update(void) {}
uint32_t Encoder_GetCountsPerTurn(uint8_t wheel) { return wheel < 2U ? 832U : 0U; }
uint8_t Encoder_IsReady(void) { return encoder_ready; }
HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *h, uint32_t ch)
{ h->started |= 1U << ch; return HAL_OK; }
static void coast(void)
{
    assert(htim10.compare[0] == 0 && htim11.compare[0] == 0);
    assert(htim1.compare[3] == 0 && htim1.compare[2] == 0);
}
static void brake(void)
{
    assert(htim10.compare[0] == 16800 && htim11.compare[0] == 16800);
    assert(htim1.compare[3] == 16800 && htim1.compare[2] == 16800);
}
static void start(void)
{
    tick = 0; encoder_ready = 1U; enc_a.speed_rpm = enc_b.speed_rpm = 0;
    htim1.arr = htim10.arr = htim11.arr = 16799;
    motor_init(); SpeedPI_ControlInit();
    assert(motor_stop_brake_enabled); coast();
    enc_a.count = enc_b.count = 0;
    assert(SpeedPI_TryEnableUntil(250));
    assert(SpeedPI_TrySetTargetUntil(20, 20, 250));
    SpeedPI_ControlTick(); assert(SpeedPI_IsEnabled());
    assert(htim10.compare[0] != htim11.compare[0]);
    assert(htim1.compare[3] != htim1.compare[2]);
}
int main(void)
{
    start(); enc_a.speed_rpm = NAN; SpeedPI_ControlTick();
    assert(!SpeedPI_IsEnabled()); coast();
    tick += 5; SpeedPI_ControlTick(); coast();
    start(); assert(SpeedPI_TrySetTargetUntil(FLT_MAX, 20, 250));
    SpeedPI_ControlTick(); assert(!SpeedPI_IsEnabled()); coast();
    start(); encoder_ready = 0; SpeedPI_ControlTick();
    assert(!SpeedPI_IsEnabled()); coast();
    /* Normal explicit disarm and lease expiry brake once, then periodic release. */
    start(); tick = 10; SpeedPI_SetEnabled(0); brake();
    tick = 159; SpeedPI_SetEnabled(0); SpeedPI_ControlTick(); brake();
    tick = 160; SpeedPI_ControlTick(); coast();
    start(); tick = 250; SpeedPI_ControlTick();
    assert(!SpeedPI_IsEnabled() && SpeedPI_HasTimedOut()); brake();
    tick = 399; SpeedPI_ControlTick(); brake();
    tick = 400; SpeedPI_ControlTick(); coast();
    /* Fault arriving during a brake pulse must immediately cancel both pulses. */
    start(); SpeedPI_SetEnabled(0); brake();
    enc_b.speed_rpm = INFINITY; SpeedPI_ControlTick(); coast();
    /* PI在非零目标下恰好零输出，不应短接制动正在正常运行的车轮。 */
    start(); SpeedPI_SetGains(1, 0);
    SpeedPI_SetEnabled(0); SpeedPI_SetEnabled(1); /* 新参数从清零的PI状态开始。 */
    assert(SpeedPI_TrySetTargetUntil(20, 20, 250)); SpeedPI_ControlTick();
    enc_a.speed_rpm = enc_b.speed_rpm = 20;
    tick = 5; SpeedPI_ControlTick(); coast(); assert(SpeedPI_IsEnabled());
    tick = 10; SpeedPI_SetEnabled(0); brake();
    /* 真实控制器+驱动：速度/PWM归零也必须制动，而不仅是显式STOP。 */
    start(); tick = 10; assert(SpeedPI_TrySetTargetUntil(0, 0, 250));
    SpeedPI_ControlTick(); brake();
    tick = 160; SpeedPI_ControlTick(); coast();
    start(); assert(SpeedPI_TrySetPwmUntil(500, 500, 250)); SpeedPI_ControlTick();
    tick = 10; assert(SpeedPI_TrySetPwmUntil(0, 0, 250)); SpeedPI_ControlTick(); brake();
    tick = 160; SpeedPI_ControlTick(); coast();
    /* 一整圈的距离任务：先驱动，再进入终点，确认低速后才能锁存到位。 */
    start();
    assert(SpeedPI_TrySetDistanceUntil(1, WHEEL_CIRCUMFERENCE_M,
                                     WHEEL_CIRCUMFERENCE_M, 40, 250) == DISTANCE_ACCEPTED);
    SpeedPI_ControlTick();
    enc_a.count = enc_b.count = 832; enc_a.speed_rpm = enc_b.speed_rpm = 20;
    tick = 5; SpeedPI_ControlTick(); brake(); assert(!SpeedPI_PositionDone());
    enc_a.speed_rpm = enc_b.speed_rpm = 0;
    for (tick = 10; tick <= 105; tick += 5) { SpeedPI_ControlTick(); brake(); }
    assert(SpeedPI_PositionDone());
    tick = 155; SpeedPI_ControlTick(); coast();
    /* 航向到达目标时触发短制动；制动结束不等于航向已经静稳。 */
    start(); SpeedPI_UpdateYaw(0, 0, 1);
    assert(SpeedPI_TrySetHeadingUntil(1, 30, 40, 0, 250) == HEADING_ACCEPTED);
    SpeedPI_ControlTick();
    tick = 5; SpeedPI_UpdateYaw(30, 10, 1); SpeedPI_ControlTick(); brake();
    assert(!SpeedPI_HeadingDone());
    for (tick = 10; tick <= 205; tick += 5) {
        SpeedPI_UpdateYaw(30, 0, 1); SpeedPI_ControlTick();
        if (tick < 155) { brake(); } else { coast(); }
    }
    assert(SpeedPI_HeadingDone());
    puts("PASS: controller+real driver fault coast, ordinary STOP/lease brake and bounded release");
}

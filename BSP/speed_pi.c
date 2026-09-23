#include "speed_pi.h"
#include <math.h>

static SpeedPI speed_pi_a, speed_pi_b;
static volatile float speed_target_a_rpm, speed_target_b_rpm;
static volatile uint8_t enabled, timed_out;
static volatile uint8_t pwm_mode;
static volatile float pwm_target_a, pwm_target_b;
static volatile uint32_t last_command_tick;

static uint32_t Lock(void)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    return mask;
}
static void Unlock(uint32_t mask)
{
    if (mask == 0U) { __enable_irq(); }
}
static void ResetOutput(void)
{
    pwm_mode=0U;
    pwm_target_a=pwm_target_b=0;
    speed_target_a_rpm = speed_target_b_rpm = 0.0f;
    speed_pi_a.error_last = speed_pi_b.error_last = 0.0f;
    speed_pi_a.output = speed_pi_b.output = 0.0f;
}
void SpeedPI_Init(SpeedPI *pi, float kp, float ki, float limit)
{
    pi->kp=kp; pi->ki=ki; pi->output_limit=limit;
    pi->error_last=0.0f; pi->output=0.0f;
}
float SpeedPI_Update(SpeedPI *pi, float target_rpm, float measured_rpm)
{
    float error=target_rpm-measured_rpm;
    float delta=pi->kp*(error-pi->error_last)+pi->ki*error;
    pi->output+=delta;
    if (pi->output > pi->output_limit) { pi->output=pi->output_limit; }
    if (pi->output < -pi->output_limit) { pi->output=-pi->output_limit; }
    pi->error_last=error;
    return pi->output;
}
void SpeedPI_ControlInit(void)
{
    SpeedPI_Init(&speed_pi_a,3.0f,0.5f,SPEED_PI_OUTPUT_LIMIT);
    SpeedPI_Init(&speed_pi_b,3.0f,0.5f,SPEED_PI_OUTPUT_LIMIT);
    ResetOutput();
    enabled=0U; timed_out=0U; last_command_tick=HAL_GetTick();
}
/* RUN/STOP 均清除旧目标和积分；STOP 后 TIM4 不会重新产生 PWM。 */
void SpeedPI_SetEnabled(uint8_t value)
{
    uint32_t mask=Lock();
    enabled=0U;
    ResetOutput();
    motor_stop();
    timed_out=0U;
    last_command_tick=HAL_GetTick();
    enabled=value ? 1U : 0U;
    Unlock(mask);
}
uint8_t SpeedPI_IsEnabled(void) { return enabled; }
uint8_t SpeedPI_HasTimedOut(void) { return timed_out; }
uint8_t SpeedPI_IsPwmMode(void) { return pwm_mode; }
uint8_t SpeedPI_TrySetTarget(float a, float b)
{
    uint32_t mask;
    uint8_t accepted=0U;
    if (!isfinite(a) || !isfinite(b)) { return 0U; }
    mask=Lock();
    if (enabled) {
        if (pwm_mode) {
            ResetOutput();
            motor_stop();
        }
        speed_target_a_rpm=a; speed_target_b_rpm=b;
        last_command_tick=HAL_GetTick();
        accepted=1U;
    }
    Unlock(mask);
    return accepted;
}
uint8_t SpeedPI_TrySetPwm(float a, float b)
{
    uint32_t mask;
    uint8_t accepted=0U;
    if (!isfinite(a) || !isfinite(b) || a < 0.0f || a > MOTOR_DUTY_MAX ||
        b < 0.0f || b > MOTOR_DUTY_MAX) { return 0U; }
    mask=Lock();
    if (enabled) {
        if (!pwm_mode) {
            ResetOutput();
            motor_stop();
            pwm_mode=1U;
        }
        pwm_target_a=a; pwm_target_b=b;
        last_command_tick=HAL_GetTick();
        accepted=1U;
    }
    Unlock(mask);
    return accepted;
}
void SpeedPI_SetTarget(float a, float b) { (void)SpeedPI_TrySetTarget(a,b); }
void SpeedPI_GetTarget(float *a, float *b)
{
    uint32_t mask=Lock();
    if (a) { *a=speed_target_a_rpm; }
    if (b) { *b=speed_target_b_rpm; }
    Unlock(mask);
}
void SpeedPI_SetGains(float kp, float ki)
{
    if (isfinite(kp) && isfinite(ki) && kp>=0.0f && kp<=100.0f && ki>=0.0f && ki<=100.0f) {
        uint32_t mask=Lock();
        speed_pi_a.kp=kp; speed_pi_b.kp=kp;
        speed_pi_a.ki=ki; speed_pi_b.ki=ki;
        Unlock(mask);
    }
}
/* TIM4 每 5 ms 运行，看门狗不依赖串口/IMU 主循环能否继续执行。 */
void SpeedPI_ControlTick(void)
{
    Encoder_update();
    if (enabled && (uint32_t)(HAL_GetTick()-last_command_tick)>=SPEED_PI_COMMAND_TIMEOUT_MS) {
        enabled=0U; timed_out=1U;
        ResetOutput();
    }
    if (!enabled) { motor_stop(); return; }
    /* PWM 模式仍测速并检查超时，但跳过 PI，避免覆盖直接输出。 */
    if (pwm_mode) {
        motor_set(MOTORA,pwm_target_a);
        motor_set(MOTORB,pwm_target_b);
        return;
    }
    motor_set(MOTORA,SpeedPI_Update(&speed_pi_a,speed_target_a_rpm,enc_a.speed_rpm));
    motor_set(MOTORB,SpeedPI_Update(&speed_pi_b,speed_target_b_rpm,enc_b.speed_rpm));
}

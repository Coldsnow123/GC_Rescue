/* 本文件负责控制状态与保护；PI公式请看speed_pi.c。对外API沿用原工程命名。 */
#include "speed_pi.h"
#include "position_loop.h"
#include "heading_loop.h"
#include <math.h>

typedef enum { CONTROL_SPEED, CONTROL_PWM, CONTROL_POSITION, CONTROL_HEADING } ControlMode;
typedef enum { LOCAL_WATCHDOG, BOARD_DEADLINE } DeadlineMode;
static SpeedPI pi_a, pi_b;
static HeadingLoop heading;
static uint32_t last_heading_task, heading_started, heading_relative;
static float heading_request, heading_kp = 2.0f, heading_kd = 0.15f;
static volatile float yaw_deg, yaw_rate;
static volatile uint32_t yaw_tick;
static volatile uint8_t yaw_valid;
static PositionLoop position_a, position_b;
static uint32_t last_position_task, position_started;
static volatile uint8_t position_done;
static volatile uint8_t enabled, timed_out;
static volatile ControlMode mode;
static volatile float target_a, target_b;
static volatile uint32_t last_command_tick, target_deadline_tick;

/* 主循环写目标与TIM4读取之间，必须原子更新两个轮子、模式和有效期。 */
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
static uint8_t ExpiredAt(uint32_t now)
{
    return enabled && ((uint32_t)(now - last_command_tick) >= MOTOR_COMMAND_TIMEOUT_MS ||
                       (int32_t)(now - target_deadline_tick) >= 0);
}
static uint8_t ValidDeadline(uint32_t deadline, uint32_t now)
{
    int32_t remaining = (int32_t)(deadline - now);
    return remaining > 0 && remaining <= (int32_t)MOTOR_DEADLINE_MAX_MS;
}
static void ClearTargets(void)
{
    target_a = target_b = 0.0f;
    mode = CONTROL_SPEED;
    position_a = (PositionLoop){0}; position_b = (PositionLoop){0};
    position_done = 0U;
    heading = (HeadingLoop){0};
    SpeedPI_Reset(&pi_a);
    SpeedPI_Reset(&pi_b);
}
/* 调用者已关中断，或位于TIM4；STOP和超时都清除历史目标。 */
static void StopLocked(uint8_t timeout)
{
    enabled = 0U;
    timed_out = timeout;
    ClearTargets();
    motor_stop();
}
/* 非有限运算/传感器失效必须立即00，不能启动或保留普通停车制动。 */
static void FaultStopLocked(void)
{
    enabled = 0U;
    timed_out = 1U;
    ClearTargets();
    motor_coast();
}
static void EnableLocked(uint32_t now, uint32_t deadline)
{
    StopLocked(0U);
    last_position_task = 0U;
    last_heading_task = 0U;
    last_command_tick = now;
    target_deadline_tick = deadline;
    enabled = 1U;
}
void SpeedPI_ControlInit(void)
{
    yaw_valid = 0U;
    SpeedPI_Init(&pi_a, MOTOR_DEFAULT_KP, MOTOR_DEFAULT_KI, MOTOR_SPEED_PWM_LIMIT);
    SpeedPI_Init(&pi_b, MOTOR_DEFAULT_KP, MOTOR_DEFAULT_KI, MOTOR_SPEED_PWM_LIMIT);
    StopLocked(0U);
    last_position_task = 0U;
    last_heading_task = 0U;
    last_command_tick = HAL_GetTick();
    target_deadline_tick = last_command_tick;
}
void SpeedPI_SetEnabled(uint8_t value)
{
    uint32_t mask = Lock();
    uint32_t now = HAL_GetTick();
    if (value && Encoder_IsReady()) {
        EnableLocked(now, now + MOTOR_COMMAND_TIMEOUT_MS);
    } else {
        StopLocked(0U);
    }
    Unlock(mask);
}
uint8_t SpeedPI_TryEnableUntil(uint32_t deadline)
{
    uint32_t mask = Lock();
    uint32_t now = HAL_GetTick();
    uint8_t accepted = !enabled && Encoder_IsReady() && ValidDeadline(deadline, now);
    if (accepted) { EnableLocked(now, deadline); }
    Unlock(mask);
    return accepted;
}
void SpeedPI_DisarmTimeout(void)
{
    uint32_t mask = Lock();
    StopLocked(1U);
    Unlock(mask);
}
uint8_t SpeedPI_CommandExpired(void) { return ExpiredAt(HAL_GetTick()); }
uint8_t SpeedPI_IsEnabled(void) { return enabled; }
uint8_t SpeedPI_HasTimedOut(void) { return timed_out; }
uint8_t SpeedPI_IsPositionMode(void) { return mode == CONTROL_POSITION; }
uint8_t SpeedPI_PositionDone(void) { return mode == CONTROL_POSITION && position_done; }
uint8_t SpeedPI_IsPwmMode(void) { return mode == CONTROL_PWM; }

static uint8_t ValidTarget(float a, float b, ControlMode requested_mode)
{
    if (!isfinite(a) || !isfinite(b)) { return 0U; }
    if (requested_mode == CONTROL_PWM) {
        return a >= 0.0f && a <= MOTOR_DUTY_MAX && b >= 0.0f && b <= MOTOR_DUTY_MAX;
    }
    return 1U; /* 已通过有限数校验；不再限制速度目标幅度。 */
}
static uint8_t SetTarget(float a, float b, ControlMode requested_mode,
                         DeadlineMode deadline_mode, uint32_t deadline)
{
    if (!ValidTarget(a, b, requested_mode)) { return 0U; }
    uint32_t mask = Lock();
    uint32_t now = HAL_GetTick();
    if (ExpiredAt(now)) { StopLocked(1U); }
    if (!enabled || (deadline_mode == BOARD_DEADLINE && !ValidDeadline(deadline, now))) {
        Unlock(mask);
        return 0U;
    }
    if (mode != requested_mode) {
        ClearTargets();
        motor_stop();
        mode = requested_mode;
    }
    target_a = a;
    target_b = b;
    last_command_tick = now;
    target_deadline_tick = deadline_mode == BOARD_DEADLINE ? deadline : now + MOTOR_COMMAND_TIMEOUT_MS;
    Unlock(mask);
    return 1U;
}
uint8_t SpeedPI_TrySetTarget(float a, float b)
{
    return SetTarget(a, b, CONTROL_SPEED, LOCAL_WATCHDOG, 0U);
}
uint8_t SpeedPI_TrySetPwm(float a, float b)
{
    return SetTarget(a, b, CONTROL_PWM, LOCAL_WATCHDOG, 0U);
}
uint8_t SpeedPI_TrySetTargetUntil(float a, float b, uint32_t deadline)
{
    return SetTarget(a, b, CONTROL_SPEED, BOARD_DEADLINE, deadline);
}
uint8_t SpeedPI_TrySetPwmUntil(float a, float b, uint32_t deadline)
{
    return SetTarget(a, b, CONTROL_PWM, BOARD_DEADLINE, deadline);
}
/* 同任务只续期，原点只在新ID首次接受时采样；切换模式后旧ID不得重启。 */
uint8_t SpeedPI_TrySetDistanceUntil(uint32_t task_id, float a_m, float b_m,
                                   float max_rpm, uint32_t deadline)
{
    if (!task_id || !PositionLoop_ValidRequest(a_m, b_m, max_rpm)) { return DISTANCE_BAD_ARGUMENT; }
    uint32_t mask = Lock(), now = HAL_GetTick();
    if (ExpiredAt(now)) { StopLocked(1U); }
    if (!enabled || !Encoder_IsReady() || !ValidDeadline(deadline, now)) {
        Unlock(mask); return DISTANCE_NOT_ARMED;
    }
    if (task_id <= last_position_task) {
        if (task_id != last_position_task || mode != CONTROL_POSITION ||
            a_m != position_a.distance_m || b_m != position_b.distance_m ||
            max_rpm != position_a.max_rpm) { Unlock(mask); return DISTANCE_STALE; }
    } else {
        PositionLoop next_a, next_b;
        if (!PositionLoop_Begin(&next_a, enc_a.count, Encoder_GetCountsPerTurn(0), a_m, max_rpm) ||
            !PositionLoop_Begin(&next_b, enc_b.count, Encoder_GetCountsPerTurn(1), b_m, max_rpm)) {
            Unlock(mask); return DISTANCE_BAD_ARGUMENT;
        }
        ClearTargets(); motor_stop();
        position_a = next_a; position_b = next_b;
        mode = CONTROL_POSITION; last_position_task = task_id; position_started = now;
    }
    last_command_tick = now; target_deadline_tick = deadline;
    Unlock(mask); return DISTANCE_ACCEPTED;
}
void SpeedPI_UpdateYaw(float angle, float rate, uint8_t valid)
{
    uint32_t mask = Lock();
    yaw_valid = valid && isfinite(angle) && isfinite(rate);
    if (yaw_valid) { yaw_deg = angle; yaw_rate = rate; yaw_tick = HAL_GetTick(); }
    Unlock(mask);
}
uint32_t SpeedPI_YawAgeMs(void)
{
    return yaw_valid ? (uint32_t)(HAL_GetTick() - yaw_tick) : UINT32_MAX;
}
uint8_t SpeedPI_YawReady(void) { return SpeedPI_YawAgeMs() <= 50U; }
uint8_t SpeedPI_IsHeadingMode(void) { return mode == CONTROL_HEADING; }
uint8_t SpeedPI_HeadingDone(void) { return mode == CONTROL_HEADING && heading.done; }
uint8_t SpeedPI_SetHeadingGains(float kp, float kd)
{
    if (!isfinite(kp) || !isfinite(kd) || kp <= 0.0f || kp > 20.0f || kd < 0.0f || kd > 5.0f) { return 0U; }
    uint32_t mask = Lock(); heading_kp = kp; heading_kd = kd; Unlock(mask); return 1U;
}
void SpeedPI_GetHeadingGains(float *kp, float *kd)
{
    uint32_t mask = Lock(); *kp = heading_kp; *kd = heading_kd; Unlock(mask);
}
void SpeedPI_GetHeadingTelemetry(float values[4])
{
    uint32_t mask = Lock();
    values[0] = heading.target_deg; values[1] = heading.error_deg;
    values[2] = mode == CONTROL_HEADING ? (heading.done ? 2.0f : 1.0f) : 0.0f;
    values[3] = (float)(last_heading_task & 65535U);
    Unlock(mask);
}
uint8_t SpeedPI_TrySetHeadingUntil(uint32_t task, float angle, float max_rpm,
                                  uint32_t relative, uint32_t deadline)
{
    if (!task || !HeadingLoop_Valid(angle, max_rpm, relative)) { return HEADING_BAD_ARGUMENT; }
    uint32_t mask = Lock(), now = HAL_GetTick();
    if (ExpiredAt(now)) { StopLocked(1U); }
    if (!enabled || !Encoder_IsReady() || !ValidDeadline(deadline, now)) {
        Unlock(mask); return HEADING_NOT_ARMED;
    }
    if (!SpeedPI_YawReady()) { FaultStopLocked(); Unlock(mask); return HEADING_NO_SENSOR; }
    if (task <= last_heading_task) {
        if (task != last_heading_task || mode != CONTROL_HEADING || angle != heading_request ||
            relative != heading_relative || max_rpm != heading.max_rpm) {
            Unlock(mask); return HEADING_STALE;
        }
    } else {
        ClearTargets(); motor_stop();
        HeadingLoop_Begin(&heading, yaw_deg, angle, max_rpm, relative);
        last_heading_task = task; heading_request = angle; heading_relative = relative;
        heading_started = now; mode = CONTROL_HEADING;
    }
    last_command_tick = now; target_deadline_tick = deadline;
    Unlock(mask); return HEADING_ACCEPTED;
}
void SpeedPI_SetTarget(float a, float b) { (void)SpeedPI_TrySetTarget(a, b); }
void SpeedPI_GetTarget(float *a, float *b)
{
    uint32_t mask = Lock();
    if (a) { *a = mode != CONTROL_PWM ? target_a : 0.0f; }
    if (b) { *b = mode != CONTROL_PWM ? target_b : 0.0f; }
    Unlock(mask);
}
void SpeedPI_SetGains(float kp, float ki)
{
    if (!isfinite(kp) || !isfinite(ki) || kp < 0.0f || kp > 100.0f || ki < 0.0f || ki > 100.0f) { return; }
    uint32_t mask = Lock();
    pi_a.kp = pi_b.kp = kp;
    pi_a.ki = pi_b.ki = ki;
    Unlock(mask);
}
/* 零目标采用撤销该轮驱动，不做驻车保持，避免旧PI输出继续推车。 */
static float WheelOutput(SpeedPI *pi, float target, float measured)
{
    if (target == 0.0f) {
        SpeedPI_Reset(pi);
        return 0.0f;
    }
    return SpeedPI_Update(pi, target, measured);
}

/* TIM4每5ms调用：1测速，2保护，3计算，4输出。 */
void SpeedPI_ControlTick(void)
{
    Encoder_update();
    if (ExpiredAt(HAL_GetTick())) { StopLocked(1U); }
    if (!Encoder_IsReady() || !isfinite(enc_a.speed_rpm) || !isfinite(enc_b.speed_rpm)) {
        FaultStopLocked();
    }
    if (!enabled) { motor_stop(); return; }

    if (mode == CONTROL_POSITION) {
        if (!position_done && (uint32_t)(HAL_GetTick() - position_started) >= POSITION_TIMEOUT_MS) {
            StopLocked(1U); return;
        }
        target_a = PositionLoop_Update(&position_a, enc_a.count, enc_a.speed_rpm);
        target_b = PositionLoop_Update(&position_b, enc_b.count, enc_b.speed_rpm);
        if (!isfinite(target_a) || !isfinite(target_b)) { FaultStopLocked(); return; }
        position_done = position_a.done && position_b.done;
    }
    if (mode == CONTROL_HEADING) {
        if (!SpeedPI_YawReady()) { FaultStopLocked(); return; }
        if (!heading.done && (uint32_t)(HAL_GetTick()-heading_started) >= 30000U) {
            StopLocked(1U); return;
        }
        target_b = HeadingLoop_Update(&heading, yaw_deg, yaw_rate,
                                     enc_a.speed_rpm, enc_b.speed_rpm, heading_kp, heading_kd);
        target_a = -target_b;
        if (!isfinite(target_b)) { FaultStopLocked(); return; }
    }
    float duty_a, duty_b;
    if (mode == CONTROL_PWM) {
        duty_a = target_a;
        duty_b = target_b;
    } else {
        duty_a = WheelOutput(&pi_a, target_a, enc_a.speed_rpm);
        duty_b = WheelOutput(&pi_b, target_b, enc_b.speed_rpm);
    }
    /* 极端有限目标也可能令PI中间运算溢出；整车锁止，禁止自动恢复。 */
    if (!isfinite(duty_a) || !isfinite(duty_b)) {
        FaultStopLocked();
        return;
    }
    /* 非零速度目标下的瞬时零转矩不是停车；只让真正零目标触发短制动。 */
    if (mode != CONTROL_PWM && target_a != 0.0f && duty_a == 0.0f) { motor_release(MOTORA); }
    else { motor_set(MOTORA, duty_a); }
    if (mode != CONTROL_PWM && target_b != 0.0f && duty_b == 0.0f) { motor_release(MOTORB); }
    else { motor_set(MOTORB, duty_b); }
}

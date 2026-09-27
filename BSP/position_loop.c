#include "position_loop.h"
#include "motor_config.h"
#include <math.h>
#include <limits.h>

/* 只在本文件使用的调试参数，单位直接写在名称中；不放进公共头文件。 */
static const float position_gain_per_s = 2.0f;   /* 距离误差乘此值，得到目标线速度。 */
static const float position_tolerance_m = 0.003f; /* 剩余距离不超过3mm，开始判断到位。 */
static const float position_settle_rpm = 5.0f;    /* 轮速不超过5rpm，才累计稳定时间。 */
static const uint8_t position_settle_ticks = 20U; /* 连续20个5ms周期，即100ms。 */

uint8_t PositionLoop_ValidRequest(float a_m, float b_m, float max_rpm)
{
    /* 当前固件的协议范围：每轮相对距离±20m，任务速度上限(0,300]rpm。 */
    return isfinite(a_m) && isfinite(b_m) && isfinite(max_rpm) &&
           fabsf(a_m) <= 20.0f && fabsf(b_m) <= 20.0f &&
           max_rpm > 0.0f && max_rpm <= 300.0f;
}

uint8_t PositionLoop_Begin(PositionLoop *loop, int32_t origin, uint32_t cpr,
                           float distance_m, float max_rpm)
{
    if (!loop || !cpr || !PositionLoop_ValidRequest(distance_m, 0, max_rpm) ||
        origin == INT32_MIN || origin == INT32_MAX) { return 0U; }
    /* 只在接新任务时检查终点可表示范围；双精度避免大累计计数处丢低位。 */
    double target = (double)origin + (double)distance_m * cpr / WHEEL_CIRCUMFERENCE_M;
    if (target <= INT32_MIN || target >= INT32_MAX) { return 0U; }
    /* 零距离明确表示这一轮不参与任务，不能因外力移动再反向驱动。 */
    *loop = (PositionLoop){.origin=origin, .counts_per_turn=cpr,
                           .distance_m=distance_m, .max_rpm=max_rpm,
                           .done=(distance_m == 0.0f)};
    return 1U;
}

float PositionLoop_Update(PositionLoop *loop, int32_t count, float measured_rpm)
{
    if (!loop || !loop->counts_per_turn || !isfinite(measured_rpm) ||
        count == INT32_MIN || count == INT32_MAX) { return NAN; }
    if (loop->done) { return 0.0f; }
    /* 先求相对计数再转浮点，避免累计里程很大时丢失毫米级增量。 */
    int64_t delta = (int64_t)count - loop->origin;
    float travelled = (float)delta * (WHEEL_CIRCUMFERENCE_M / loop->counts_per_turn);
    float error = loop->distance_m - travelled;
    if (fabsf(error) <= position_tolerance_m) {
        if (fabsf(measured_rpm) <= position_settle_rpm) {
            if (++loop->settled >= position_settle_ticks) { loop->done = 1U; }
        } else { loop->settled = 0U; }
        return 0.0f;
    }
    loop->settled = 0U;
    float rpm = error * (position_gain_per_s * 60.0f / WHEEL_CIRCUMFERENCE_M);
    if (rpm > loop->max_rpm) { rpm = loop->max_rpm; }
    if (rpm < -loop->max_rpm) { rpm = -loop->max_rpm; }
    return rpm;
}

#include "position_loop.h"
#include "motor_config.h"
#include <math.h>
#include <limits.h>

uint8_t PositionLoop_ValidRequest(float a_m, float b_m, float max_rpm)
{
    return isfinite(a_m) && isfinite(b_m) && isfinite(max_rpm) &&
           fabsf(a_m) <= POSITION_MAX_DISTANCE_M && fabsf(b_m) <= POSITION_MAX_DISTANCE_M &&
           max_rpm > 0.0f && max_rpm <= POSITION_MAX_RPM;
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
    if (fabsf(error) <= POSITION_TOLERANCE_M) {
        if (fabsf(measured_rpm) <= POSITION_SETTLE_RPM) {
            if (++loop->settled >= POSITION_SETTLE_TICKS) { loop->done = 1U; }
        } else { loop->settled = 0U; }
        return 0.0f;
    }
    loop->settled = 0U;
    float rpm = error * (POSITION_GAIN_PER_S * 60.0f / WHEEL_CIRCUMFERENCE_M);
    if (rpm > loop->max_rpm) { rpm = loop->max_rpm; }
    if (rpm < -loop->max_rpm) { rpm = -loop->max_rpm; }
    return rpm;
}

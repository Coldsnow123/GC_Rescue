#include "heading_loop.h"
#include "motor_config.h"
#include <math.h>

float HeadingLoop_Wrap(float angle_deg)
{
    float a = fmodf(angle_deg + 180.0f, 360.0f);
    if (a < 0.0f) { a += 360.0f; }
    return a - 180.0f; /* [-180,180)，恰好半圈统一右转。 */
}
uint8_t HeadingLoop_Valid(float angle_deg, float max_rpm, uint32_t relative)
{
    /* 原地转向100rpm约223°/s，为当前±250°/s陀螺量程留余量。 */
    return isfinite(angle_deg) && fabsf(angle_deg) <= 180.0f &&
           isfinite(max_rpm) && max_rpm > 0.0f && max_rpm <= 100.0f && relative <= 1U;
}
void HeadingLoop_Begin(HeadingLoop *loop, float current_deg, float angle_deg,
                       float max_rpm, uint32_t relative)
{
    *loop = (HeadingLoop){0};
    loop->target_deg = HeadingLoop_Wrap(angle_deg + (relative ? current_deg : 0.0f));
    loop->max_rpm = max_rpm;
    loop->error_deg = HeadingLoop_Wrap(loop->target_deg - current_deg);
}
float HeadingLoop_Update(HeadingLoop *loop, float yaw_deg, float yaw_rate_dps,
                         float left_rpm, float right_rpm, float kp, float kd)
{
    if (!isfinite(yaw_deg) || !isfinite(yaw_rate_dps) ||
        !isfinite(left_rpm) || !isfinite(right_rpm)) { return NAN; }
    loop->error_deg = HeadingLoop_Wrap(loop->target_deg - yaw_deg);
    if (loop->done) { return 0.0f; }
    /* 角度误差<=1°且角速度<=3°/s、两轮<=5rpm，持续200ms才锁存到位。 */
    if (fabsf(loop->error_deg) <= 1.0f) {
        if (fabsf(yaw_rate_dps) <= 3.0f && fabsf(left_rpm) <= 5.0f && fabsf(right_rpm) <= 5.0f) {
            loop->settled_ms += 5U;
            if (loop->settled_ms >= 200U) { loop->done = 1U; }
        } else { loop->settled_ms = 0U; }
        return 0.0f;
    }
    loop->settled_ms = 0U;
    /* PD输出车体角速度，再由轮距转换到左右轮rpm；无第三个角速度闭环。 */
    float omega_dps = kp * loop->error_deg - kd * yaw_rate_dps;
    float rpm = omega_dps * 0.01745329252f * 0.175f * 30.0f / WHEEL_CIRCUMFERENCE_M;
    if (!isfinite(rpm)) { return NAN; }
    return fmaxf(-loop->max_rpm, fminf(loop->max_rpm, rpm));
}

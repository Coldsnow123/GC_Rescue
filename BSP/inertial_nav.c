#include "inertial_nav.h"
#include "bsp_encoder.h"

#include <math.h>

static const float gravity_mps2 = 9.80665f; /* 标准重力加速度，将g换算为m/s²。 */
static const float deg_to_rad = 0.0174532925199433f; /* π/180，角度换算为弧度。 */
static const float wheel_track_m = 0.175f; /* A左轮到D右轮的实测轮距，单位m。 */
static const float wheel_yaw_time_constant_s = 1.0f; /* 编码器纠偏时间常数，单位s。 */

static InertialNav_State nav;
static float previous_left_m;
static float previous_right_m;
static float wheel_yaw_deg;

static float WrapDegrees(float angle)
{
    if (!isfinite(angle)) { return NAN; }
    angle = fmodf(angle, 360.0f);
    if (angle > 180.0f) { angle -= 360.0f; }
    if (angle <= -180.0f) { angle += 360.0f; }
    return angle;
}

static float ClampDt(float dt_s)
{
    if (!isfinite(dt_s) || dt_s <= 0.0f) {
        return 0.005f;
    }
    return (dt_s > 0.05f) ? 0.05f : dt_s;
}

void InertialNav_Init(void)
{
    nav = (InertialNav_State){0};
    previous_left_m = Encoder_GetDistanceM(0U);
    previous_right_m = Encoder_GetDistanceM(1U);
    wheel_yaw_deg = 0.0f;
}

void InertialNav_Update(float ax_g, float ay_g, float az_g,
                        float gx_dps, float gy_dps, float gz_dps,
                        float pitch_deg, float roll_deg, float dt_s)
{
    float dt = ClampDt(dt_s);
    float pitch = pitch_deg * deg_to_rad;
    float roll = roll_deg * deg_to_rad;
    float yaw;
    float ax_body;
    float ay_body;
    float az_body;
    float ax_world;
    float ay_world;
    float accel_norm;

    (void)gx_dps;
    (void)gy_dps;
    /* 去除重力在机体 XY 轴上的投影，再绕 yaw 转到水平世界坐标。 */
    ax_body = ax_g - sinf(pitch);
    ay_body = ay_g + sinf(roll) * cosf(pitch);
    az_body = az_g - cosf(pitch) * cosf(roll);
    (void)az_body;
    accel_norm = sqrtf(ax_g * ax_g + ay_g * ay_g + az_g * az_g);
    /* 陀螺仪提供快速航向；轮程提供慢速漂移校正。车体坐标为前/上，
     * 左转为正。调用者需先把倒置安装的传感器 Z 角速度取反。 */
    nav.yaw_rate_dps = gz_dps;
    float gyro_yaw = WrapDegrees(nav.yaw_deg + gz_dps * dt);
    float left_m = Encoder_GetDistanceM(0U);
    float right_m = Encoder_GetDistanceM(1U);
    if (Encoder_IsReady() && wheel_track_m > 0.0f) {
        wheel_yaw_deg = WrapDegrees(wheel_yaw_deg +
                          ((right_m - previous_right_m) -
                           (left_m - previous_left_m)) / wheel_track_m /
                          deg_to_rad);
    }
    /* 越障冲击时加速度模长明显偏离1g，暂缓使用轮式航向修正。 */
    if (Encoder_IsReady() && accel_norm > 0.8f && accel_norm < 1.2f) {
        float correction = dt / (wheel_yaw_time_constant_s + dt);
        float heading_error = WrapDegrees(wheel_yaw_deg - gyro_yaw);
        nav.yaw_deg = WrapDegrees(gyro_yaw + correction * heading_error);
    } else {
        nav.yaw_deg = gyro_yaw;
    }
    previous_left_m = left_m;
    previous_right_m = right_m;
    yaw = nav.yaw_deg * deg_to_rad;
    ax_world = (ax_body * cosf(yaw) - ay_body * sinf(yaw)) * gravity_mps2;
    ay_world = (ax_body * sinf(yaw) + ay_body * cosf(yaw)) * gravity_mps2;
    nav.vx_mps += ax_world * dt;
    nav.vy_mps += ay_world * dt;
    nav.x_m += nav.vx_mps * dt;
    nav.y_m += nav.vy_mps * dt;
}

const InertialNav_State *InertialNav_GetState(void) { return &nav; }
float InertialNav_GetX(void) { return nav.x_m; }
float InertialNav_GetY(void) { return nav.y_m; }
float InertialNav_GetVx(void) { return nav.vx_mps; }
float InertialNav_GetVy(void) { return nav.vy_mps; }
float InertialNav_GetYaw(void) { return nav.yaw_deg; }
float InertialNav_GetYawRate(void) { return nav.yaw_rate_dps; }

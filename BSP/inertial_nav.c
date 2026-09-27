#include "inertial_nav.h"

#include <math.h>

static const float gravity_mps2 = 9.80665f; /* 标准重力加速度，将g换算为m/s²。 */
static const float deg_to_rad = 0.0174532925199433f; /* π/180，角度换算为弧度。 */

static InertialNav_State nav;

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
}

void InertialNav_Update(float ax_g, float ay_g, float az_g,
                        float gx_dps, float gy_dps, float gz_dps,
                        float pitch_deg, float roll_deg, float dt_s)
{
    float dt = ClampDt(dt_s);
    float pitch = pitch_deg * deg_to_rad;
    float roll = roll_deg * deg_to_rad;
    float yaw = nav.yaw_deg * deg_to_rad;
    float ax_body;
    float ay_body;
    float az_body;
    float ax_world;
    float ay_world;

    (void)gx_dps;
    (void)gy_dps;
    /* 去除重力在机体 XY 轴上的投影，再绕 yaw 转到水平世界坐标。 */
    ax_body = ax_g - sinf(pitch);
    ay_body = ay_g + sinf(roll) * cosf(pitch);
    az_body = az_g - cosf(pitch) * cosf(roll);
    (void)az_body;
    ax_world = (ax_body * cosf(yaw) - ay_body * sinf(yaw)) * gravity_mps2;
    ay_world = (ax_body * sinf(yaw) + ay_body * cosf(yaw)) * gravity_mps2;

    nav.yaw_rate_dps = gz_dps;
    nav.yaw_deg += gz_dps * dt;
    while (nav.yaw_deg > 180.0f) { nav.yaw_deg -= 360.0f; }
    while (nav.yaw_deg <= -180.0f) { nav.yaw_deg += 360.0f; }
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

#ifndef C03D_INERTIAL_NAV_H
#define C03D_INERTIAL_NAV_H /* 头文件保护，防止重复包含。 */

#include <stdint.h>

typedef struct {
    float x_m;
    float y_m;
    float vx_mps;
    float vy_mps;
    float yaw_deg; /* 陀螺仪与差速编码器融合的相对航向，左转为正。 */
    float yaw_rate_dps;
} InertialNav_State;

void InertialNav_Init(void);
void InertialNav_Update(float ax_g, float ay_g, float az_g,
                       float gx_dps, float gy_dps, float gz_dps,
                       float pitch_deg, float roll_deg, float dt_s);
const InertialNav_State *InertialNav_GetState(void);
float InertialNav_GetX(void);
float InertialNav_GetY(void);
float InertialNav_GetVx(void);
float InertialNav_GetVy(void);
float InertialNav_GetYaw(void);
float InertialNav_GetYawRate(void);

#endif

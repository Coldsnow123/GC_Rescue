#ifndef C03D_HEADING_LOOP_H
#define C03D_HEADING_LOOP_H /* 航向外环头文件保护。 */
#include <stdint.h>

typedef struct {
    float target_deg, error_deg, max_rpm;
    uint16_t settled_ms;
    uint8_t done;
} HeadingLoop;

float HeadingLoop_Wrap(float angle_deg);
uint8_t HeadingLoop_Valid(float angle_deg, float max_rpm, uint32_t relative);
void HeadingLoop_Begin(HeadingLoop *loop, float current_deg, float angle_deg,
                       float max_rpm, uint32_t relative);
/* 5ms更新；返回右轮目标rpm，左轮取反。Kp单位1/s，Kd无量纲。 */
float HeadingLoop_Update(HeadingLoop *loop, float yaw_deg, float yaw_rate_dps,
                         float left_rpm, float right_rpm, float kp, float kd);
#endif

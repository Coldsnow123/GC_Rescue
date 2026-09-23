#include "filter.h"

#define ALPHA  0.95f    // 对陀螺仪的信任度: 95%
#define DT     0.005f   // 控制周期 5ms
static float pitch = 0;    // 滤波后的角度 (平衡控制用这个!)

void ComplementaryFilter(float acc_angle, float gyro)
{
    // 95%相信陀螺仪积分 + 5%相信加速度计
    pitch = ALPHA * (pitch + gyro * DT) + (1 - ALPHA) * acc_angle;
    //      ①陀螺仪积分(短时超准)      ②加速度计拉力(长期纠偏)
}

float ComplementaryFilter_GetPitch(void)
{
    return pitch;
}

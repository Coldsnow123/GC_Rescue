#ifndef _BSP_ENCODER_H_
#define _BSP_ENCODER_H_

#include "bsp_system.h"


#define ENCODER_PPR  13.0F
#define GEAR_REDUCTION 30.0F //传动比
#define ENCODER_CPR  1560.0F
#define CONTORL_PERIOD 0.005F

typedef struct
{
    int32_t count;  //累计脉冲，用于里程计算
    float speed_rpm;//输出轴转速



} Encoder_data;

extern Encoder_data enc_a,enc_b;

void encoder_init(void);
void Encoder_update(void);


#endif // _BSP_ENCODER_H_
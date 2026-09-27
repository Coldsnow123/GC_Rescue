#include <assert.h>
#include <math.h>
#include <limits.h>
#include <stdio.h>
#include "bsp_encoder.h"
#include "tim.h"
static TIM_TypeDef regs_a, regs_b;
TIM_HandleTypeDef htim2, htim5;
static int fail_start;
HAL_StatusTypeDef HAL_TIM_Encoder_Start(TIM_HandleTypeDef *h, uint32_t channel) {
    assert(channel == TIM_CHANNEL_ALL);
    if(fail_start || h->started) return HAL_ERROR;
    h->started=1; return HAL_OK;
}
HAL_StatusTypeDef HAL_TIM_Encoder_Stop(TIM_HandleTypeDef *h, uint32_t channel) {
    assert(channel == TIM_CHANNEL_ALL); h->started=0; return HAL_OK;
}
static void init(unsigned mode_a, unsigned mode_b) {
    regs_a.SMCR=mode_a;regs_b.SMCR=mode_b;
    htim2.Instance=&regs_a;htim5.Instance=&regs_b;
    htim2.arr=UINT32_MAX;htim5.arr=UINT32_MAX;
    encoder_init();
}
static void raw_move(int a, int b) {
    htim2.counter+=(uint32_t)a;
    htim5.counter+=(uint32_t)b;
    Encoder_update();
}
/* 以下通用距离/回绕测试按逻辑方向移动；实测极性单独断言。 */
static void move(int a, int b) {
    raw_move(a*ENCODER_A_DIRECTION,b*ENCODER_B_DIRECTION);
}
static void near(float a,float b) { assert(fabsf(a-b)<0.002f); }
int main(void) {
    /* 实机A正PWM导致TIM2递减，修正后必须报告正rpm与正里程。 */
    init(TIM_ENCODERMODE_TI1,TIM_ENCODERMODE_TI1);
    raw_move(-8,0);assert(enc_a.count==8);assert(enc_a.speed_rpm>0.0f);
    encoder_init();raw_move(8,0);assert(enc_a.count==-8);assert(enc_a.speed_rpm<0.0f);
    init(TIM_ENCODERMODE_TI1,TIM_ENCODERMODE_TI2);assert(Encoder_IsReady());
    assert(Encoder_GetCountsPerTurn(0)==832&&Encoder_GetCountsPerTurn(1)==832);
    move(-1,1);assert(enc_a.count==-1&&enc_b.count==1);
    near(enc_a.speed_rpm,-60.0f/(832*.005f));near(enc_b.speed_rpm,-enc_a.speed_rpm);
    move(1,-1);assert(enc_a.count==0&&enc_b.count==0);near(enc_a.speed_rpm,0);
    encoder_init();assert(enc_a.count==0&&enc_b.count==0);
    for(unsigned i=0;i<200;i++)move(i<32?5:4,i<32?-5:-4);
    assert(enc_a.count==832&&enc_b.count==-832);
    near(Encoder_GetDistanceM(0),0.20420352f);near(Encoder_GetDistanceM(1),-0.20420352f);
    near(Encoder_RpmToMps(60),0.20420352f);
    near(Encoder_RpmToMps(-100),-0.3403392f);
    /* 停转20ms后窗口清空；首样本用实际已采样周期，不引入四倍缩小。 */
    for(unsigned i=0;i<4;i++)move(0,0);
    near(enc_a.speed_rpm,0);near(enc_b.speed_rpm,0);
    init(TIM_ENCODERMODE_TI12,TIM_ENCODERMODE_TI1);
    assert(Encoder_GetCountsPerTurn(0)==1664&&Encoder_GetCountsPerTurn(1)==832);
    for(unsigned i=0;i<4;i++)move(8,4);
    near(enc_a.speed_rpm,enc_b.speed_rpm);
    /* 正向跨低16位65535以及反向跨零；TIM2/TIM5均使用32bit实际计数。 */
    init(TIM_ENCODERMODE_TI1,TIM_ENCODERMODE_TI1);
    for(unsigned i=0;i<7000;i++)move(10,-10);
    assert(enc_a.count==70000&&enc_b.count==-70000);
    near(enc_a.speed_rpm,10*60.0f/(832*.005f));near(enc_b.speed_rpm,-enc_a.speed_rpm);
    encoder_init();move(2,-2);assert(enc_a.count==2&&enc_b.count==-2);
    enc_a.count=INT32_MAX-1;enc_b.count=INT32_MIN+1;move(5,-5);
    assert(enc_a.count==INT32_MAX&&enc_b.count==INT32_MIN);
    init(0,TIM_ENCODERMODE_TI1);assert(!Encoder_IsReady());move(2,2);assert(enc_a.count==0);
    init(TIM_ENCODERMODE_TI1,TIM_ENCODERMODE_TI1);htim2.arr=100000;encoder_init();assert(!Encoder_IsReady());
    init(TIM_ENCODERMODE_TI1,TIM_ENCODERMODE_TI1);htim5.arr=100000;encoder_init();assert(!Encoder_IsReady());
    fail_start=1;init(TIM_ENCODERMODE_TI1,TIM_ENCODERMODE_TI1);assert(!Encoder_IsReady());
    assert(Encoder_GetCountsPerTurn(2)==0);near(Encoder_GetDistanceM(2),0);
    puts("PASS: MG370 832/1664 CPR, signed/reverse/wrap/reset, 20ms speed window, 65mm odometry, saturation/init failure");
}

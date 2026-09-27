#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include "bsp_motor.h"
TIM_HandleTypeDef htim1,htim10,htim11;
HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *h,uint32_t ch) {
    h->started|=1U<<ch;return HAL_OK;
}
static void outputs(uint32_t a,uint32_t ar,uint32_t b,uint32_t br) {
    assert(htim10.compare[0]==a);assert(htim11.compare[0]==ar);
    /* D的IN1=PE14/CH4，IN2=PE13/CH3；CH1/2属于未使用的C接口。 */
    assert(htim1.compare[3]==b);assert(htim1.compare[2]==br);
    assert(htim1.compare[0]==0&&htim1.compare[1]==0);
}
/* AT8236真值表：01/10驱动，11刹车，00滑行。逐拍验证驱动时间，
 * 避免只比较与实现同型的CCR计算；覆盖两种方向及0/满量程。 */
static void truth(MOTOR_ID motor,float requested,unsigned drive_ticks) {
    motor_set(motor,requested);
    unsigned c1=motor==MOTORA?htim10.compare[0]:htim1.compare[3];
    unsigned c2=motor==MOTORA?htim11.compare[0]:htim1.compare[2];
    unsigned forward=0,reverse=0,brake=0,coast=0;
    for(unsigned tick=0;tick<16800;tick++) {
        unsigned pos=tick<c1,neg=tick<c2;
        if(pos&&!neg)forward++;else if(!pos&&neg)reverse++;
        else if(pos&&neg)brake++;else coast++;
    }
    if(requested>0){assert(forward==drive_ticks);assert(reverse==0);}
    else if(requested<0){assert(reverse==drive_ticks);assert(forward==0);}
    if(requested!=0){assert(coast==0);assert(brake+drive_ticks==16800);}
    else {assert(coast==16800);assert(brake==0);assert(forward==0&&reverse==0);}
}
int main(void) {
    htim1.arr=htim10.arr=htim11.arr=16799;
    motor_init();outputs(0,0,0,0);
    assert(htim1.started==12&&htim10.started==1&&htim11.started==1);
    for(int m=0;m<2;m++) {
        truth((MOTOR_ID)m,0,0);truth((MOTOR_ID)m,500,8400);
        truth((MOTOR_ID)m,-500,8400);truth((MOTOR_ID)m,900,15120);
        truth((MOTOR_ID)m,1000,16800);truth((MOTOR_ID)m,-1000,16800);
        truth((MOTOR_ID)m,500.5f,8409);truth((MOTOR_ID)m,-250.25f,4205);
        truth((MOTOR_ID)m,0.125f,3);truth((MOTOR_ID)m,999,16784);
    }
    motor_set(MOTORA,500);motor_set(MOTORB,-200);outputs(16800,8400,13440,16800);
    motor_set(MOTORA,NAN);motor_set(MOTORB,INFINITY);outputs(0,0,0,0);
    motor_set(MOTORA,INT_MIN);motor_set(MOTORB,INT_MAX);outputs(0,16800,16800,0);
    motor_stop();outputs(0,0,0,0);
    motor_set((MOTOR_ID)2,500);outputs(0,0,0,0);
    htim1.arr=1999;htim10.arr=999;htim11.arr=16799;
    motor_set(MOTORA,500);motor_set(MOTORB,500);outputs(1000,8400,2000,1000);
    motor_set(MOTORA,-500);outputs(500,16800,2000,1000);
    /* 16位CCR无法表达65536：保持饱和防溢出；本工程ARR=16799不触及。 */
    htim1.arr=65535;motor_set(MOTORB,1000);assert(htim1.compare[3]==65535);
    motor_stop();outputs(0,0,0,0);
    puts("PASS: MOTOR D CH4/CH3 mapping, AT8236 drive/brake truth table, both directions, fractional duty, zero coast, limits and timer periods");
}

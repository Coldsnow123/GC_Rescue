#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "scheduler.h"
#include "imu.h"
IMU_Data imu;
static uint32_t tick;
static uint8_t valid, good=1;
static float published_rate, published_dt;
uint32_t HAL_GetTick(void) {return tick;}
uint8_t IMU_Update(void) {return good;}
float ComplementaryFilter_GetPitch(void) {return 0;}
void Duoji_Process(void) {}
void UartApp_Process(void) {}
void buzzer_task(void) {}
void InertialNav_Update(float a,float b,float c,float d,float e,float f,float g,float h,float dt) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)g;(void)h;
    published_rate=f;published_dt=dt;
}
float InertialNav_GetYaw(void) {return 12;}
float InertialNav_GetYawRate(void) {return published_rate;}
void SpeedPI_UpdateYaw(float yaw,float rate,uint8_t ok) {(void)yaw;(void)rate;valid=ok;}
int main(int argc,char **argv) {
    assert(argc==2);int scenario=atoi(argv[1]);
    scheduler_init();tick=5;imu.gz=-10;scheduler_run();
    assert(valid&&published_rate==10&&fabsf(published_dt-.005f)<1e-6f);
    tick=10;good=0;scheduler_run();assert(!valid);
    tick=15;good=1;scheduler_run();assert(valid&&fabsf(published_dt-.010f)<1e-6f);
    if(scenario==0) {tick=66;} /* 成功采样之间51ms，不能恢复绝对航向信任。 */
    else {tick=20;imu.gz=scenario==1?245:NAN;}
    scheduler_run();assert(!valid);
    imu.gz=0;tick+=5;scheduler_run();assert(!valid); /* 锁存，不能下次读成功就清除。 */
    printf("PASS: scheduler yaw axis, dt, recovery and latched reference loss scenario %d\n",scenario);
}

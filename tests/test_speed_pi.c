#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include "speed_pi.h"
#include "position_loop.h"
volatile Encoder_data enc_a,enc_b;
static uint32_t tick;
static uint8_t encoder_ready=1;
static float duty[2];
uint32_t HAL_GetTick(void) { return tick; }
void Encoder_update(void) {}
uint32_t Encoder_GetCountsPerTurn(uint8_t wheel) { return wheel < 2 ? 832U : 0U; }
uint8_t Encoder_IsReady(void) { return encoder_ready; }
void motor_set(MOTOR_ID id,float value) { duty[id]=value; }
void motor_stop(void) { duty[0]=duty[1]=0; }
void motor_coast(void) { motor_stop(); }
void motor_release(MOTOR_ID id) { motor_set(id, 0); }
static void near(float a,float b) { assert(fabsf(a-b)<.0001f); }
int main(void) {
    SpeedPI pi;
    SpeedPI_Init(&pi,2,.05f,999);
    near(SpeedPI_Update(&pi,20,0),41);
    near(SpeedPI_Update(&pi,20,0),42);
    near(SpeedPI_Update(&pi,20,10),22.5f);
    SpeedPI_Reset(&pi);near(SpeedPI_Update(&pi,-20,0),-41);
    for(unsigned i=0;i<2000;i++)SpeedPI_Update(&pi,100,0);
    near(pi.output,999);assert(SpeedPI_Update(&pi,-100,0)<999);
    near(SpeedPI_Update(&pi,NAN,0),0);near(pi.output,0);
    SpeedPI_ControlInit();assert(!SpeedPI_IsEnabled());
    SpeedPI_SetEnabled(1);assert(SpeedPI_TrySetTarget(20,-20));SpeedPI_ControlTick();
    near(duty[0],41);near(duty[1],-41);
    assert(SpeedPI_TrySetTarget(260,-300));SpeedPI_ControlTick();
    {float a,b;SpeedPI_GetTarget(&a,&b);near(a,260);near(b,-300);}
    assert(duty[0]>0&&duty[1]<0);assert(!SpeedPI_TrySetTarget(NAN,0));
    assert(SpeedPI_TrySetTarget(0,0));SpeedPI_ControlTick();near(duty[0],0);near(duty[1],0);
    assert(SpeedPI_TrySetTarget(20,20));SpeedPI_ControlTick();near(duty[0],41);
    assert(SpeedPI_TrySetPwm(500.5f,250.25f));SpeedPI_ControlTick();near(duty[0],500.5f);
    assert(SpeedPI_TrySetTarget(20,20));SpeedPI_ControlTick();near(duty[0],41);
    enc_a.speed_rpm=NAN;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());near(duty[0],0);
    enc_a.speed_rpm=0;encoder_ready=0;SpeedPI_SetEnabled(1);assert(!SpeedPI_IsEnabled());
    assert(!SpeedPI_TryEnableUntil(100));
    encoder_ready=1;tick=UINT32_MAX-10;assert(SpeedPI_TryEnableUntil(tick+20));
    assert(SpeedPI_TrySetPwmUntil(20,30,tick+20));tick=9;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());
    /* 取消业务限幅不允许内部溢出继续使能，两轮一起锁止。 */
    SpeedPI_SetEnabled(1);assert(SpeedPI_TrySetTarget(FLT_MAX,20));
    SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());near(duty[0],0);near(duty[1],0);
    SpeedPI_SetEnabled(1);assert(SpeedPI_TrySetTarget(20,FLT_MAX));
    SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());near(duty[0],0);near(duty[1],0);
    SpeedPI_Init(&pi,0,0,999);
    assert(isnan(SpeedPI_Update(&pi,FLT_MAX,-FLT_MAX)));near(pi.output,0);
    SpeedPI_Init(&pi,1,0,999);near(SpeedPI_Update(&pi,FLT_MAX,0),999);
    assert(isnan(SpeedPI_Update(&pi,-FLT_MAX,0)));near(pi.output,0);
    SpeedPI_SetEnabled(1);assert(SpeedPI_TrySetTarget(260,-300));SpeedPI_ControlTick();
    assert(SpeedPI_IsEnabled());assert(!SpeedPI_TrySetPwm(1000.1f,0));
    /* 相对任务同ID重复不重置原点；模式切换后不得用旧ID复活。 */
    tick=0;enc_a.count=enc_b.count=0;SpeedPI_ControlInit();SpeedPI_SetEnabled(1);
    assert(SpeedPI_TrySetDistanceUntil(1,.1f,-.1f,60,200)==DISTANCE_ACCEPTED);
    SpeedPI_ControlTick();assert(duty[0]>0&&duty[1]<0);
    enc_a.count=407;enc_b.count=-407;
    assert(SpeedPI_TrySetDistanceUntil(1,.1f,-.1f,60,200)==DISTANCE_ACCEPTED);
    assert(SpeedPI_TrySetDistanceUntil(1,.2f,-.1f,60,200)==DISTANCE_STALE);
    for(unsigned i=0;i<20;i++) {tick+=5;SpeedPI_ControlTick();}
    assert(SpeedPI_PositionDone());near(duty[0],0);near(duty[1],0);
    enc_a.count=0;enc_b.count=0;
    assert(SpeedPI_TrySetDistanceUntil(1,.1f,-.1f,60,300)==DISTANCE_ACCEPTED);
    SpeedPI_ControlTick();assert(SpeedPI_PositionDone());near(duty[0],0);
    assert(SpeedPI_TrySetTargetUntil(20,20,300));
    assert(!SpeedPI_IsPositionMode());
    assert(SpeedPI_TrySetDistanceUntil(1,.1f,-.1f,60,300)==DISTANCE_STALE);
    assert(SpeedPI_TrySetDistanceUntil(2,.1f,-.1f,60,300)==DISTANCE_ACCEPTED);
    tick=300;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());assert(!SpeedPI_PositionDone());
    tick=0;SpeedPI_SetEnabled(1);
    assert(SpeedPI_TrySetDistanceUntil(1,1,1,60,200)==DISTANCE_ACCEPTED);
    for(tick=100;tick<=POSITION_TIMEOUT_MS;tick+=100) {
        assert(SpeedPI_TrySetDistanceUntil(1,1,1,60,tick+200)==DISTANCE_ACCEPTED);
        SpeedPI_ControlTick();
    }
    assert(!SpeedPI_IsEnabled());near(duty[0],0);near(duty[1],0);
    SpeedPI_SetEnabled(1);
    assert(SpeedPI_TrySetDistanceUntil(1,1,1,60,tick+200)==DISTANCE_ACCEPTED);
    enc_b.count=INT32_MAX;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());near(duty[0],0);
    enc_b.count=0;
    puts("PASS: MG370 PI default step, saturation recovery, zero-target release, mode reset, finite checks, readiness/deadline");
}

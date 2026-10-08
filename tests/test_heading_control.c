#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "speed_pi.h"
#include "heading_loop.h"
volatile Encoder_data enc_a,enc_b;
static uint32_t tick;
static float duty[2];
uint32_t HAL_GetTick(void) {return tick;}
void Encoder_update(void) {}
uint32_t Encoder_GetCountsPerTurn(uint8_t w) {return w<2?832:0;}
uint8_t Encoder_IsReady(void) {return 1;}
void motor_set(MOTOR_ID id,float v) {duty[id]=v;}
void motor_stop(void) {duty[0]=duty[1]=0;}
void motor_coast(void) { motor_stop(); }
void motor_release(MOTOR_ID id) { motor_set(id, 0); }
static void ready(float yaw) {
    SpeedPI_ControlInit();SpeedPI_UpdateYaw(yaw,0,1);SpeedPI_SetEnabled(1);
}
int main(void) {
    HeadingLoop h;
    assert(HeadingLoop_Wrap(180)==-180);
    assert(!HeadingLoop_Valid(NAN,40,1));assert(!HeadingLoop_Valid(181,40,1));
    assert(!HeadingLoop_Valid(90,101,1));assert(!HeadingLoop_Valid(90,0,1));assert(!HeadingLoop_Valid(90,40,2));
    HeadingLoop_Begin(&h,179,-179,40,0);
    assert(fabsf(h.error_deg-2)<.001f);
    assert(HeadingLoop_Update(&h,179,0,0,0,2,.15f)>0);
    HeadingLoop_Begin(&h,-179,179,40,0);
    assert(HeadingLoop_Update(&h,-179,0,0,0,2,.15f)<0);
    ready(170);
    assert(SpeedPI_TrySetHeadingUntil(1,30,40,1,200)==HEADING_ACCEPTED);
    SpeedPI_ControlTick();assert(duty[0]<0&&duty[1]>0);
    float v[4];SpeedPI_GetHeadingTelemetry(v);assert(v[0]==-160&&v[2]==1);
    SpeedPI_UpdateYaw(-160,0,1);
    assert(SpeedPI_TrySetHeadingUntil(1,30,40,1,200)==HEADING_ACCEPTED);
    SpeedPI_GetHeadingTelemetry(v);assert(v[0]==-160);
    assert(SpeedPI_TrySetHeadingUntil(1,31,40,1,200)==HEADING_STALE);
    for(unsigned i=0;i<40;i++) {
        tick+=5;SpeedPI_UpdateYaw(-160,0,1);
        assert(SpeedPI_TrySetHeadingUntil(1,30,40,1,tick+200)==HEADING_ACCEPTED);
        SpeedPI_ControlTick();
    }
    assert(SpeedPI_HeadingDone());assert(duty[0]==0&&duty[1]==0);
    SpeedPI_UpdateYaw(0,0,1);SpeedPI_ControlTick();assert(SpeedPI_HeadingDone()&&duty[1]==0);
    assert(SpeedPI_TrySetTargetUntil(0,0,tick+200));
    assert(SpeedPI_TrySetHeadingUntil(1,30,40,1,tick+200)==HEADING_STALE);
    assert(SpeedPI_TrySetHeadingUntil(2,-90,40,1,tick+200)==HEADING_ACCEPTED);
    tick+=51;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled()&&duty[0]==0&&duty[1]==0);
    ready(0);SpeedPI_UpdateYaw(0,0,0);
    assert(SpeedPI_TrySetHeadingUntil(1,90,40,1,tick+200)==HEADING_NO_SENSOR);
    assert(!SpeedPI_IsEnabled());
    tick=UINT32_MAX-10U;ready(0);
    assert(SpeedPI_TrySetHeadingUntil(1,90,40,1,tick+200)==HEADING_ACCEPTED);
    tick+=20;SpeedPI_ControlTick();assert(SpeedPI_IsEnabled());
    tick+=31;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());
    tick=0;ready(0);
    assert(SpeedPI_TrySetHeadingUntil(1,90,40,1,200)==HEADING_ACCEPTED);
    for(unsigned i=0;i<300;i++) {
        tick+=100;SpeedPI_UpdateYaw(0,0,1);
        assert(SpeedPI_TrySetHeadingUntil(1,90,40,1,tick+200)==HEADING_ACCEPTED);
        SpeedPI_ControlTick();
    }
    assert(!SpeedPI_IsEnabled());
    assert(!SpeedPI_SetHeadingGains(0,0));assert(!SpeedPI_SetHeadingGains(2,NAN));
    assert(SpeedPI_SetHeadingGains(2,.15f));
    /* 简化惯性模型验证左右90度和跨边界的收敛；不是实车精度证明。 */
    for(int sign=-1;sign<=1;sign+=2) {
        float yaw=175, rate=0;
        HeadingLoop_Begin(&h,yaw,sign*90.0f,40,1);
        for(unsigned i=0;i<6000&&!h.done;i++) {
            float rpm=HeadingLoop_Update(&h,yaw,rate,-rate*.448718f,rate*.448718f,2,.15f);
            assert(isfinite(rpm)&&fabsf(rpm)<=40);
            rate += .05f*(rpm/.448718f-rate);
            yaw=HeadingLoop_Wrap(yaw+rate*.005f);
        }
        assert(h.done&&fabsf(HeadingLoop_Wrap(h.target_deg-yaw))<=1);
    }
    puts("PASS: heading wrap/sign/PD simulation, duplicate lease, mode replay, done latch, stale IMU, tick wrap, 30s timeout");
}

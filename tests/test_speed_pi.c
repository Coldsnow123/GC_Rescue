#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "speed_pi.h"
volatile Encoder_data enc_a,enc_b;
static uint32_t tick;
static uint8_t encoder_ready=1;
static float duty[2];
uint32_t HAL_GetTick(void) { return tick; }
void Encoder_update(void) {}
uint8_t Encoder_IsReady(void) { return encoder_ready; }
void motor_set(MOTOR_ID id,float value) { duty[id]=value; }
void motor_stop(void) { duty[0]=duty[1]=0; }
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
    assert(!SpeedPI_TrySetTarget(101,0));assert(!SpeedPI_TrySetTarget(NAN,0));
    assert(SpeedPI_TrySetTarget(0,0));SpeedPI_ControlTick();near(duty[0],0);near(duty[1],0);
    assert(SpeedPI_TrySetTarget(20,20));SpeedPI_ControlTick();near(duty[0],41);
    assert(SpeedPI_TrySetPwm(500.5f,250.25f));SpeedPI_ControlTick();near(duty[0],500.5f);
    assert(SpeedPI_TrySetTarget(20,20));SpeedPI_ControlTick();near(duty[0],41);
    enc_a.speed_rpm=NAN;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());near(duty[0],0);
    enc_a.speed_rpm=0;encoder_ready=0;SpeedPI_SetEnabled(1);assert(!SpeedPI_IsEnabled());
    assert(!SpeedPI_TryEnableUntil(100));
    encoder_ready=1;tick=UINT32_MAX-10;assert(SpeedPI_TryEnableUntil(tick+20));
    assert(SpeedPI_TrySetPwmUntil(20,30,tick+20));tick=9;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());
    puts("PASS: MG370 PI default step, saturation recovery, zero-target release, mode reset, finite checks, readiness/deadline");
}

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "protocol.h"
#include "justfloat.h"
#include "speed_pi.h"
#include "imu.h"
#include "usart.h"
UART_HandleTypeDef huart2={0}, huart3={1};
Encoder_data enc_a,enc_b;
IMU_Data imu;
static uint32_t tick;
static float duty[2];
static uint8_t wire[2][132];
static unsigned sent[2];
uint32_t HAL_GetTick(void) { return tick; }
void Encoder_update(void) {}
void motor_stop(void) { duty[0]=duty[1]=0; }
void motor_set(MOTOR_ID id,float value) { duty[id]=value; }
float ComplementaryFilter_GetPitch(void) { return 0; }
float InertialNav_GetX(void) { return 0; }
float InertialNav_GetY(void) { return 0; }
float InertialNav_GetVx(void) { return 0; }
float InertialNav_GetVy(void) { return 0; }
float InertialNav_GetYaw(void) { return 0; }
float InertialNav_GetYawRate(void) { return 0; }
HAL_StatusTypeDef HAL_UART_Transmit_IT(UART_HandleTypeDef *u,uint8_t *data,uint16_t n) {
    assert(n==132); memcpy(wire[u->port],data,n); ++sent[u->port]; return HAL_OK;
}
static void snapshot(void) {
    HAL_UART_TxCpltCallback(&huart2); HAL_UART_TxCpltCallback(&huart3);
    Protocol_SendTelemetry();
}
static void ack(unsigned port,unsigned seq,unsigned cmd,unsigned status) {
    float v[32]; snapshot(); assert(JustFloat_Decode(wire[port],132,v,32));
    assert(v[21]==seq && v[22]==cmd && v[23]==status);
    assert(v[27]==port && v[28]==3030 && v[29]==1);
}
static void command(unsigned port,float cmd,float seq,float a,float b) {
    float v[]={3030,1,cmd,seq,a,b}; uint8_t bytes[28];
    assert(JustFloat_Encode(v,6,bytes,28)==28);
    /* An idle/DMA event in the middle of a frame is not a frame boundary. */
    Protocol_RxDma(port,bytes,9); Protocol_Process();
    Protocol_RxDma(port,bytes+9,19); Protocol_Process();
}
int main(void) {
    float v[32],a,b; uint8_t bytes[28],noise[1100];
    SpeedPI_ControlInit(); Protocol_Init();
    command(1,2,1,20,20); ack(1,1,2,2); assert(!SpeedPI_IsEnabled());
    command(1,4,2,0,0); ack(1,2,4,0);
    command(1,2,3,20,-20); SpeedPI_ControlTick(); assert(duty[0]>0 && duty[1]<0);
    command(0,1,11,0,0); ack(0,11,1,0); ack(1,3,2,0); /* directed ACK */
    command(1,2,4,101,0); ack(1,4,2,3); SpeedPI_GetTarget(&a,&b); assert(a==20 && b==-20);
    command(1,3,5,0,0); SpeedPI_ControlTick(); assert(!duty[0] && !duty[1]);
    command(1,2,6,20,20); ack(1,6,2,2); /* STOP remains latched */
    command(1,4,7,0,0); command(1,2,8,20,20);
    tick=499; SpeedPI_ControlTick(); assert(SpeedPI_IsEnabled());
    tick=500; SpeedPI_ControlTick(); /* deliberately no Protocol_Process */
    assert(!SpeedPI_IsEnabled() && SpeedPI_HasTimedOut() && !duty[0] && !duty[1]);
    command(1,2,9,20,20); ack(1,9,2,2);
    tick=UINT32_MAX-100; command(1,4,10,0,0); command(1,2,12,20,20);
    tick=398; SpeedPI_ControlTick(); assert(SpeedPI_IsEnabled());
    tick=399; SpeedPI_ControlTick(); assert(!SpeedPI_IsEnabled());
    command(0,4,20,1,0); ack(0,20,4,3); assert(!SpeedPI_IsEnabled());
    command(0,99,21,0,0); ack(0,21,99,1);
    command(0,6,22,-1,1); ack(0,22,6,3);
    /* Invalid schema does not arm or overwrite the previous ACK. */
    command(0,4,1.5f,0,0); ack(0,22,6,3);
    {float bad[]={3031,1,4,23,0,0}; JustFloat_Encode(bad,6,bytes,28);}
    Protocol_RxDma(0,bytes,28); Protocol_Process(); assert(!SpeedPI_IsEnabled());
    {float bad[]={3030,1,4,23,NAN,0}; assert(!JustFloat_Encode(bad,6,bytes,28));}
    memset(noise,0xA5,sizeof(noise));
    Protocol_RxDma(0,noise,sizeof(noise)); Protocol_Process(); /* ring overflow */
    command(0,1,24,0,0); ack(0,24,1,0);
    Protocol_NotifyRxError(0); Protocol_Process(); command(0,1,25,0,0); ack(0,25,1,0);
    /* TX busy skips a snapshot; most recent ACK appears after completion. */
    {unsigned n=sent[0]; command(0,1,26,0,0); Protocol_SendTelemetry(); assert(sent[0]==n);}
    ack(0,26,1,0);
    imu.ax=INFINITY; snapshot(); assert(JustFloat_Decode(wire[0],132,v,32));
    assert(v[4]==0 && ((unsigned)v[31]&1));
    /* PWM 命令仍需要显式使能，ACK按来源口；输出不被PI覆盖。 */
    imu.ax=0; tick=1000;
    command(1,7,40,500.5f,250.25f); ack(1,40,7,2); assert(!SpeedPI_IsPwmMode());
    command(1,4,41,0,0); command(1,7,42,500.5f,250.25f); ack(1,42,7,0);
    assert(SpeedPI_IsPwmMode());
    SpeedPI_GetTarget(&a,&b); assert(a==0 && b==0);
    enc_a.speed_rpm=50; enc_b.speed_rpm=-50;
    SpeedPI_ControlTick(); assert(duty[0]==500.5f && duty[1]==250.25f);
    snapshot(); assert(JustFloat_Decode(wire[1],132,v,32));
    assert(((unsigned)v[31]&4) && v[2]==0 && v[3]==0);
    command(0,1,43,0,0); ack(0,43,1,0); ack(1,42,7,0);
    /* 非法PWM不截断、不切模式、不刷新命令超时。 */
    tick=1499;
    command(1,7,44,1000.5f,0); ack(1,44,7,3);
    command(1,7,45,0,1000.5f); ack(1,45,7,3);
    command(1,7,46,-0.125f,0); ack(1,46,7,3);
    command(1,7,47,0,-0.125f); ack(1,47,7,3);
    assert(!SpeedPI_TrySetPwm(1000.5f,0));
    assert(!SpeedPI_TrySetPwm(NAN,0) && !SpeedPI_TrySetPwm(0,NAN));
    assert(!SpeedPI_TrySetPwm(INFINITY,0) && !SpeedPI_TrySetPwm(0,-INFINITY));
    assert(!SpeedPI_TrySetPwm(-0.125f,0));
    SpeedPI_ControlTick(); assert(duty[0]==500.5f && duty[1]==250.25f);
    tick=1500; SpeedPI_ControlTick();
    assert(!SpeedPI_IsEnabled() && SpeedPI_HasTimedOut() && !duty[0] && !duty[1]);
    assert(!SpeedPI_IsPwmMode()); command(1,7,48,200,200); ack(1,48,7,2);
    /* 小数、100%端点、零值；切回速度模式后仍可反向。 */
    enc_a.speed_rpm=enc_b.speed_rpm=0;
    command(0,4,49,0,0); command(0,7,50,1000.0f,0.125f); ack(0,50,7,0);
    SpeedPI_ControlTick(); assert(duty[0]==1000.0f && duty[1]==0.125f);
    command(0,7,65,0.125f,1000.0f); ack(0,65,7,0);
    SpeedPI_ControlTick(); assert(duty[0]==0.125f && duty[1]==1000.0f);
    command(0,7,51,0,0); SpeedPI_ControlTick();
    assert(SpeedPI_IsPwmMode() && !duty[0] && !duty[1]);
    enc_a.speed_rpm=50; enc_b.speed_rpm=-50;
    SpeedPI_ControlTick(); assert(!duty[0] && !duty[1]);
    enc_a.speed_rpm=enc_b.speed_rpm=0;
    command(0,2,52,20,-20); SpeedPI_ControlTick();
    assert(!SpeedPI_IsPwmMode() && duty[0]==70 && duty[1]==-70);
    command(0,7,53,300,400); assert(!duty[0] && !duty[1]);
    SpeedPI_ControlTick(); assert(duty[0]==300 && duty[1]==400);
    command(0,6,54,3,0.5f); SpeedPI_ControlTick();
    assert(SpeedPI_IsPwmMode() && duty[0]==300 && duty[1]==400);
    command(0,2,55,10,-10); SpeedPI_ControlTick();
    assert(!SpeedPI_IsPwmMode() && duty[0]==35 && duty[1]==-35);
    command(0,7,56,200.5f,200.25f); SpeedPI_ControlTick();
    command(0,3,57,0,0); assert(!duty[0] && !duty[1]);
    SpeedPI_ControlTick(); assert(!duty[0] && !duty[1] && !SpeedPI_IsPwmMode());
    command(0,7,58,1000,1000); ack(0,58,7,2);
    /* PWM刷新与HAL计数回绕；RUN清空PWM模式和旧输出。 */
    tick=UINT32_MAX-100; command(1,4,59,0,0); command(1,7,60,120,240);
    tick=398; SpeedPI_ControlTick(); assert(SpeedPI_IsEnabled() && duty[0]==120);
    command(1,7,61,121,241); tick=897; SpeedPI_ControlTick();
    assert(SpeedPI_IsEnabled() && duty[0]==121 && duty[1]==241);
    tick=898; SpeedPI_ControlTick(); assert(SpeedPI_HasTimedOut() && !duty[0] && !duty[1]);
    command(1,4,62,0,0); command(1,7,63,100,200); SpeedPI_ControlTick();
    command(1,4,64,0,0); assert(!SpeedPI_IsPwmMode() && !duty[0] && !duty[1]);
    SpeedPI_GetTarget(&a,&b); assert(a==0 && b==0);
    puts("PASS: direct PWM float 0..1000, fractions, full duty, invalid bounds, directed ACK, telemetry mode, mode/PI reset, STOP/RUN and timeout wrap");
    puts("PASS: command validation, directed ACK, STOP latch, 500ms watchdog, tick wrap, RX recovery, TX busy, finite telemetry");
    return 0;
}

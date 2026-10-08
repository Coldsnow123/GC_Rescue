#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "protocol.h"
#include "justfloat.h"
#include "speed_pi.h"
#include "imu.h"
#include "usart.h"
#include "duoji.h"
#include "tim.h"
#include "buzzer.h"
TIM_HandleTypeDef htim12;
HAL_StatusTypeDef HAL_TIM_GenerateEvent(TIM_HandleTypeDef *h,uint32_t event) { (void)h;(void)event;return HAL_OK; }
static uint8_t imu_ready=1U;
uint8_t IMU_IsReady(void) { return imu_ready; }
HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *h,uint32_t ch) { h->started|=1U<<ch;return HAL_OK; }
HAL_StatusTypeDef HAL_TIM_PWM_Stop(TIM_HandleTypeDef *h,uint32_t ch) { h->started&=~(1U<<ch);return HAL_OK; }
UART_HandleTypeDef huart2={0}, huart3={1};
volatile Encoder_data enc_a,enc_b;
IMU_Data imu;
static uint32_t tick;
static float duty[2];
static uint8_t wire[2][196];
static unsigned sent[2];
uint32_t HAL_GetTick(void) { return tick; }
void HAL_GPIO_WritePin(void *port,uint16_t pin,GPIO_PinState state) { (void)port;(void)pin;(void)state; }
void Encoder_update(void) {}
uint32_t Encoder_GetCountsPerTurn(uint8_t wheel) { return wheel < 2 ? 832U : 0U; }
uint8_t Encoder_IsReady(void) { return 1U; }
void motor_stop(void) { duty[0]=duty[1]=0; }
void motor_coast(void) { motor_stop(); }
void motor_release(MOTOR_ID id) { motor_set(id, 0); }
void motor_set(MOTOR_ID id,float value) { duty[id]=value; }
float ComplementaryFilter_GetPitch(void) { return 0; }
float InertialNav_GetX(void) { return 0; }
float InertialNav_GetY(void) { return 0; }
float InertialNav_GetVx(void) { return 0; }
float InertialNav_GetVy(void) { return 0; }
float InertialNav_GetYaw(void) { return 0; }
float InertialNav_GetYawRate(void) { return 0; }
HAL_StatusTypeDef HAL_UART_Transmit_IT(UART_HandleTypeDef *u,uint8_t *data,uint16_t n) {
    assert(n==196); memcpy(wire[u->port],data,n); ++sent[u->port]; return HAL_OK;
}
static void snapshot(void) {
    HAL_UART_TxCpltCallback(&huart2); HAL_UART_TxCpltCallback(&huart3);
    Protocol_SendTelemetry();
}
static void ack(unsigned port,unsigned seq,unsigned cmd,unsigned status) {
    float v[48]; snapshot(); assert(JustFloat_Decode(wire[port],196,v,48));
    assert(v[21]==seq && v[22]==cmd && v[23]==status);
    assert(v[27]==port && v[28]==3030 && v[29]==3);
}
static unsigned checks;
static uint16_t packet(uint8_t *bytes,unsigned cmd,unsigned seq,uint32_t sid,uint32_t deadline,float a,float b) {
    Compact_Frame f={0}; f.command=(uint8_t)cmd;f.sequence=(uint16_t)seq;
    if(cmd==PROTO_CMD_OPEN_SESSION || cmd==PROTO_CMD_RUN) {f.length=8;}
    if(cmd==PROTO_CMD_SET_SPEED || cmd==PROTO_CMD_SET_PI || cmd==PROTO_CMD_SET_PWM || cmd==PROTO_CMD_HEADING_GAINS) {f.length=16;}
    if(f.length) {Compact_WriteU32(f.payload,sid);Compact_WriteU32(f.payload+4,deadline);}
    if(f.length==16) {Compact_WriteFloat(f.payload+8,a);Compact_WriteFloat(f.payload+12,b);}
    return Compact_Encode(&f,bytes);
}
static void command(unsigned port,unsigned cmd,unsigned seq,uint32_t sid,uint32_t deadline,float a,float b) {
    uint8_t bytes[74];uint16_t n=packet(bytes,cmd,seq,sid,deadline,a,b);
    assert(n>=10); Protocol_RxDma((uint8_t)port,bytes,9);Protocol_Process();
    Protocol_RxDma((uint8_t)port,bytes+9,(uint16_t)(n-9));Protocol_Process();++checks;
}
static void distance(unsigned seq,uint32_t task,float a,float b,float maximum) {
    Compact_Frame f={0};uint8_t bytes[74];f.command=9;f.sequence=(uint16_t)seq;f.length=24;
    Compact_WriteU32(f.payload,995);Compact_WriteU32(f.payload+4,tick+200);Compact_WriteU32(f.payload+8,task);
    Compact_WriteFloat(f.payload+12,a);Compact_WriteFloat(f.payload+16,b);Compact_WriteFloat(f.payload+20,maximum);
    uint16_t n=Compact_Encode(&f,bytes);assert(n==34);
    Protocol_RxDma(1,bytes,7);Protocol_Process();Protocol_RxDma(1,bytes+7,n-7);Protocol_Process();++checks;
}
static void servo(unsigned port,unsigned seq,uint32_t sid,uint32_t deadline,unsigned id,unsigned action,float angle) {
    Compact_Frame f={0};uint8_t bytes[74];f.command=10;f.sequence=(uint16_t)seq;f.length=14;
    Compact_WriteU32(f.payload,sid);Compact_WriteU32(f.payload+4,deadline);
    f.payload[8]=(uint8_t)id;f.payload[9]=(uint8_t)action;Compact_WriteFloat(f.payload+10,angle);
    uint16_t n=Compact_Encode(&f,bytes);assert(n==24);
    Protocol_RxDma((uint8_t)port,bytes,11);Protocol_Process();
    Protocol_RxDma((uint8_t)port,bytes+11,n-11);Protocol_Process();++checks;
}
static void heading_cmd(unsigned seq,uint32_t task,float angle,unsigned relative) {
    Compact_Frame f={0};uint8_t bytes[74];f.command=11;f.sequence=(uint16_t)seq;f.length=24;
    Compact_WriteU32(f.payload,995);Compact_WriteU32(f.payload+4,tick+200);
    Compact_WriteU32(f.payload+8,task);Compact_WriteFloat(f.payload+12,angle);
    Compact_WriteFloat(f.payload+16,40);Compact_WriteU32(f.payload+20,relative);
    uint16_t n=Compact_Encode(&f,bytes);assert(n==34);
    Protocol_RxDma(1,bytes,n);Protocol_Process();++checks;
}
static void buzz_cmd(unsigned seq,uint32_t deadline,uint32_t duration) {
    Compact_Frame f={0};uint8_t bytes[74];f.command=13;f.sequence=(uint16_t)seq;f.length=12;
    Compact_WriteU32(f.payload,995);Compact_WriteU32(f.payload+4,deadline);
    Compact_WriteU32(f.payload+8,duration);
    uint16_t n=Compact_Encode(&f,bytes);assert(n==22);
    Protocol_RxDma(1,bytes,n);Protocol_Process();++checks;
}
static void reset(uint32_t now) {
    tick=now;memset(&imu,0,sizeof imu);memset(sent,0,sizeof sent);
    enc_a.speed_rpm=enc_b.speed_rpm=0;SpeedPI_ControlInit();
    tick=now-DUOJI1_INIT_DELAY_MS;assert(Duoji_Init());tick=now;Duoji_Process();Protocol_Init();
}
static void arm(unsigned port,uint32_t sid,unsigned seq) {
    command(port,8,seq,sid,tick+300,0,0);ack(port,seq,8,0);
    command(port,4,(seq+1)&65535,sid,tick+300,0,0);ack(port,(seq+1)&65535,4,0);
    assert(SpeedPI_IsEnabled());
}
static void parser_tests(void) {
    Compact_Frame f={0},out;Compact_Parser p;
    uint8_t raw[74],bad[74];uint16_t n;unsigned i,j,found;
    assert(Compact_Crc16((const uint8_t*)"123456789",9)==0x29B1);
    f.command=7;f.length=8;f.sequence=42;
    Compact_WriteFloat(f.payload,500.5f);Compact_WriteFloat(f.payload+4,250.25f);
    n=Compact_Encode(&f,raw);
    {const uint8_t golden[]={0xA5,0x5A,2,7,8,0,42,0,0,0x40,0xFA,0x43,0,0x40,0x7A,0x43,0xB4,0x94};
     assert(n==sizeof golden && memcmp(raw,golden,n)==0);}
    /* 每个线上bit都翻转一次：均不能成为有效帧。 */
    for(i=0;i<n*8U;++i) {
        memcpy(bad,raw,n);bad[i/8]^=(uint8_t)(1U<<(i%8));Compact_Init(&p);found=0;
        for(j=0;j<n;++j) {found+=Compact_Push(&p,bad[j],0,&out);}assert(!found);
    }
    Compact_Init(&p);found=0;
    for(i=0;i<300;++i) {
        assert(!Compact_Push(&p,0x37,0,&out));
        for(j=0;j<n;++j) {found+=Compact_Push(&p,raw[j],0,&out);}
    }
    assert(found==300 && p.used==0);
    Compact_Init(&p);for(i=0;i<9;++i) {assert(!Compact_Push(&p,raw[i],0,&out));}
    Compact_Expire(&p,50);assert(p.used==0);
    found=0;for(i=0;i<n;++i) {found+=Compact_Push(&p,raw[i],51,&out);}assert(found==1);
    /* payload内含SOF仍按长度完整解码。 */
    memset(&f,0,sizeof f);f.command=99;f.length=64;memset(f.payload,0xA5,64);f.payload[1]=0x5A;
    n=Compact_Encode(&f,raw);Compact_Init(&p);found=0;
    for(i=0;i<n;++i) {found+=Compact_Push(&p,raw[i],0,&out);}assert(found==1 && out.length==64);
    puts("PASS: CRC golden vector, every bit flipped, bounded fragments/noise/embedded SOF/max payload/parser timeout");
}
int main(int argc,char **argv) {
    float a,b,v[48];uint8_t raw[74],noise[1100];uint16_t n;unsigned i;
    parser_tests();reset(1000);
    command(1,1,9,0,0,0,0);ack(1,9,1,0);
    {float legacy[]={3030,1,4,2,0,0};uint8_t bytes[28];JustFloat_Encode(legacy,6,bytes,28);
     Protocol_RxDma(1,bytes,28);Protocol_Process();assert(!SpeedPI_IsEnabled());ack(1,9,1,0);}
    command(1,7,10,123,1100,500.5f,250.25f);ack(1,10,7,4);
    arm(1,123,20);
    command(0,8,30,456,1200,0,0);ack(0,30,8,7);
    command(0,7,31,123,1200,100,100);ack(0,31,7,4);
    command(1,7,22,123,1150,500.5f,250.25f);ack(1,22,7,0);
    SpeedPI_ControlTick();assert(duty[0]==500.5f&&duty[1]==250.25f);
    snapshot();assert(JustFloat_Decode(wire[1],196,v,48));assert(((unsigned)v[31]&4) && v[2]==0 && v[3]==0);
    command(0,1,32,0,0,0,0);ack(0,32,1,0);ack(1,22,7,0);
    /* 旧序号、同序号不同载荷、新RUN不得覆盖目标；查询/PI不续期。 */
    command(1,7,21,123,1300,100,100);ack(1,21,7,6);
    command(1,7,22,123,1300,100,100);ack(1,22,7,6);
    command(1,4,23,123,1300,0,0);ack(1,23,4,7);
    tick=1100;command(1,7,22,123,1150,500.5f,250.25f);ack(1,22,7,0);
    command(1,6,23,123,1300,3,0.5f);ack(1,23,6,0);
    tick=1149;SpeedPI_ControlTick();assert(SpeedPI_IsEnabled());
    tick=1150;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled()&&SpeedPI_HasTimedOut()&&!duty[0]&&!duty[1]);
    command(1,4,24,123,1300,0,0);ack(1,24,4,4);
    command(1,8,25,123,1300,0,0);ack(1,25,8,4);
    arm(0,456,40);
    command(0,7,42,456,tick+200,1000,0.125f);SpeedPI_ControlTick();assert(duty[0]==1000&&duty[1]==0.125f);
    command(0,7,43,456,tick+200,-0.125f,0);ack(0,43,7,3);
    command(0,7,43,456,tick+200,NAN,0);ack(0,43,7,3);
    command(0,7,43,456,tick+200,1000.01f,0);ack(0,43,7,3);
    command(0,7,43,456,tick+200,0.125f,1000);ack(0,43,7,0);
    SpeedPI_ControlTick();assert(duty[0]==0.125f&&duty[1]==1000);
    command(0,2,44,456,tick+200,20,-20);SpeedPI_ControlTick();assert(!SpeedPI_IsPwmMode()&&duty[0]==70&&duty[1]==-70);
    command(0,7,45,456,tick+200,0,0);SpeedPI_ControlTick();assert(SpeedPI_IsPwmMode()&&!duty[0]&&!duty[1]);
    command(1,3,1,0,0,0,0);assert(!SpeedPI_IsEnabled());
    command(0,4,46,456,tick+200,0,0);ack(0,46,4,4);
    /* 同OPEN重发只回复，不延长领取有效期。 */
    reset(2000);command(1,8,5,222,2100,0,0);command(1,8,5,222,2100,0,0);ack(1,5,8,0);
    tick=2100;command(1,4,6,222,2200,0,0);ack(1,6,4,4);
    /* seq uint16回绕及半范围；时间uint32回绕。 */
    reset(UINT32_MAX-50U);arm(1,333,65534);
    command(1,7,0,333,tick+100U,120,240);ack(1,0,7,0);
    command(1,7,32768,333,tick+100U,300,300);ack(1,32768,7,6);
    tick=48;SpeedPI_ControlTick();assert(SpeedPI_IsEnabled()&&duty[0]==120);
    tick=49;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled()&&SpeedPI_HasTimedOut());
    /* 到期、过远、最小正deadline；接受失败不能推进seq。 */
    reset(3000);arm(1,444,1);
    command(1,7,3,444,3000,1,2);ack(1,3,7,5);
    command(1,7,3,444,2999,1,2);ack(1,3,7,5);
    command(1,7,3,444,3401,1,2);ack(1,3,7,5);
    command(1,7,3,444,3400,1,2);ack(1,3,7,0);
    command(1,7,4,444,3001,3,4);ack(1,4,7,0);tick=3001;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());
    /* 即使定时中断暂未触发，新目标也不能复活已过期输出。 */
    reset(4000);arm(1,555,1);command(1,7,3,555,4100,3,4);
    tick=4100;command(1,7,4,555,4200,5,6);assert(!SpeedPI_IsEnabled());ack(1,4,7,4);
    /* 纯本地API的500ms后备保护仍独立存在。 */
    reset(5000);SpeedPI_SetEnabled(1);assert(SpeedPI_TrySetPwm(10,20));tick=5499;SpeedPI_ControlTick();assert(SpeedPI_IsEnabled());
    tick=5500;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled()&&SpeedPI_HasTimedOut());
    /* 有效会话中CRC损坏不改变ACK、目标或有效期。 */
    reset(6000);arm(1,666,1);command(1,7,3,666,6200,500.5f,250.25f);
    n=packet(raw,7,4,666,6300,100,100);raw[18]^=1;
    Protocol_RxDma(1,raw,n);Protocol_Process();ack(1,3,7,0);
    SpeedPI_ControlTick();assert(duty[0]==500.5f&&duty[1]==250.25f);
    tick=6200;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());
    /* 收包溢出/硬件错误让当前owner锁止；之后可以查询及新会话。 */
    reset(7000);arm(1,777,1);memset(noise,0xA5,sizeof noise);
    Protocol_RxDma(1,noise,sizeof noise);Protocol_Process();assert(!SpeedPI_IsEnabled());
    command(1,1,10,0,0,0,0);ack(1,10,1,0);
    arm(1,778,11);Protocol_NotifyRxError(1);Protocol_Process();assert(!SpeedPI_IsEnabled());
    /* 同轮OPEN明确USART3优先。 */
    reset(8000);n=packet(raw,8,1,111,8200,0,0);Protocol_RxDma(0,raw,n);
    n=packet(raw,8,1,112,8200,0,0);Protocol_RxDma(1,raw,n);Protocol_Process();ack(1,1,8,0);ack(0,1,8,7);
    /* 40路v2上行、非有限值标志和TX忙保留逻辑。 */
    imu.ax=INFINITY;snapshot();assert(JustFloat_Decode(wire[0],196,v,48));assert(v[4]==0&&((unsigned)v[31]&1));
    {unsigned count=sent[0];Protocol_SendTelemetry();assert(sent[0]==count);}
    SpeedPI_GetTarget(&a,&b);assert(a==0&&b==0);
    /* 损坏的长候选包吞入多个完整帧：输入结束也必须立即排空尾部STOP。 */
    reset(9000);arm(1,901,1);
    memset(noise,0x37,74);noise[0]=0xA5;noise[1]=0x5A;noise[2]=2;
    noise[3]=99;noise[4]=64;noise[5]=noise[6]=noise[7]=0;
    n=packet(noise+8,7,3,901,9300,500.5f,250.25f);
    packet(noise+8+n,3,4,0,0,0,0);
    Protocol_RxDma(1,noise,74);Protocol_Process();
    ack(1,4,3,0);assert(!SpeedPI_IsEnabled());SpeedPI_ControlTick();assert(!duty[0]&&!duty[1]);
    /* 坏长度未凑满时，50ms超时重同步仍保留已经完整到达的STOP。 */
    reset(9000);arm(1,902,1);
    n=packet(noise+8,3,4,0,0,0,0);
    Protocol_RxDma(1,noise,(uint16_t)(8+n));Protocol_Process();assert(SpeedPI_IsEnabled());
    tick=9050;Protocol_Process();ack(1,4,3,0);assert(!SpeedPI_IsEnabled());
    /* 两层未凑满的伪长帧不能把恢复时间累加到100ms。 */
    reset(9000);arm(1,903,1);memcpy(noise+8,noise,8);
    n=packet(noise+16,3,4,0,0,0,0);
    Protocol_RxDma(1,noise,(uint16_t)(16+n));Protocol_Process();assert(SpeedPI_IsEnabled());
    tick=9050;Protocol_Process();ack(1,4,3,0);assert(!SpeedPI_IsEnabled());
    /* A停止、B停止后，仍在窗口内的旧A全套队列不能重新驱动。 */
    reset(10000);arm(1,123,1);command(1,3,4,0,0,0,0);
    arm(1,456,1);command(1,3,4,0,0,0,0);
    command(1,8,1,123,10300,0,0);ack(1,1,8,4);
    command(1,4,2,123,10300,0,0);ack(1,2,4,4);
    command(1,7,3,123,10300,500.5f,250.25f);ack(1,3,7,4);
    assert(!SpeedPI_IsEnabled());SpeedPI_ControlTick();assert(!duty[0]&&!duty[1]);
    /* 有限撤销表填满后拒绝新OPEN；不能覆盖旧记录，400ms后才释放。 */
    reset(11000);
    for(i=0;i<16;++i) {
        command(1,8,1,100+i,11400,0,0);ack(1,1,8,0);
        command(1,3,2,0,0,0,0);
    }
    command(1,8,1,999,11400,0,0);ack(1,1,8,7);
    command(0,8,1,100,11400,0,0);ack(0,1,8,4);
    tick=11400;command(1,8,1,999,11700,0,0);ack(1,1,8,0);
    /* 速度不再限制±100；协议/目标/遥测均保留原始rpm。 */
    reset(12000);arm(1,991,1);
    command(1,2,3,991,12200,260,-300);ack(1,3,2,0);
    SpeedPI_GetTarget(&a,&b);assert(a==260&&b==-300);
    SpeedPI_ControlTick();assert(duty[0]>0&&duty[1]<0);
    snapshot();assert(JustFloat_Decode(wire[1],196,v,48));assert(v[2]==260&&v[3]==-300);
    command(1,2,4,991,12200,NAN,0);ack(1,4,2,3);
    command(1,2,4,991,12200,INFINITY,0);ack(1,4,2,3);
    command(1,7,4,991,12200,900,90);ack(1,4,7,0);
    SpeedPI_ControlTick();assert(duty[0]==900&&duty[1]==90);
    command(1,3,5,0,0,0,0);assert(!SpeedPI_IsEnabled());
    reset(13000);enc_a.count=enc_b.count=0;arm(1,995,1);
    distance(3,1,.1f,-.1f,60);ack(1,3,9,0);SpeedPI_ControlTick();assert(duty[0]>0&&duty[1]<0);
    enc_a.count=407;enc_b.count=-407;distance(4,1,.1f,-.1f,60);ack(1,4,9,0);
    for(i=0;i<20;i++){tick+=5;SpeedPI_ControlTick();}
    snapshot();assert(JustFloat_Decode(wire[1],196,v,48));assert((unsigned)v[31]==24&&v[2]==0&&v[3]==0);
    distance(5,1,.1f,-.1f,60);ack(1,5,9,0);assert(SpeedPI_PositionDone());
    distance(6,1,.2f,-.1f,60);ack(1,6,9,6);
    distance(6,2,NAN,0,60);ack(1,6,9,3);
    distance(6,2,1,0,301);ack(1,6,9,3);
    command(1,2,6,995,tick+200,20,20);ack(1,6,2,0);
    distance(7,1,.1f,-.1f,60);ack(1,7,9,6);
    distance(7,2,.1f,-.1f,60);ack(1,7,9,0);
    command(0,3,1,0,0,0,0);assert(!SpeedPI_IsPositionMode()&&!SpeedPI_IsEnabled());
    distance(8,2,.1f,-.1f,60);ack(1,8,9,4);
    reset(15000);
    command(1,8,1,1234,15300,0,0);ack(1,1,8,0);
    servo(1,2,1234,15200,1,0,180);ack(1,2,10,0);
    assert(!SpeedPI_IsEnabled() && htim12.compare[TIM_CHANNEL_2]==2500 && htim12.compare[TIM_CHANNEL_1]==1500);
    servo(1,2,1234,15200,1,0,180);ack(1,2,10,0);
    servo(1,2,1234,15200,1,0,0);ack(1,2,10,6);assert(htim12.compare[TIM_CHANNEL_2]==2500);
    servo(0,3,1234,15200,1,0,0);ack(0,3,10,4);
    servo(1,3,1234,15000,1,0,0);ack(1,3,10,5);
    servo(1,3,1234,15200,0,0,0);ack(1,3,10,3);
    servo(1,3,1234,15200,1,0,NAN);ack(1,3,10,3);
    servo(1,3,1234,15200,1,0,181);ack(1,3,10,3);
    servo(1,3,1234,15200,2,2,0);ack(1,3,10,0);
    snapshot();assert(JustFloat_Decode(wire[1],196,v,48));
    assert(v[32]==180 && v[33]==90 && v[34]==2500 && v[35]==1500 && v[36]==180 && v[37]==180 && v[38]==0 && v[39]==2);
    command(1,3,4,0,0,0,0);assert(htim12.compare[TIM_CHANNEL_2]==2500);
    tick=15600;Protocol_Process();assert(htim12.compare[TIM_CHANNEL_2]==2500);
    arm(1,1235,10);
    command(1,2,12,1235,tick+100,20,20);ack(1,12,2,0);
    servo(1,13,1235,tick+300,1,3,0);ack(1,13,10,0);
    tick+=100;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());
    assert(htim12.compare[TIM_CHANNEL_2]==1500); /* 不续轮速有效期，超时不改变舵机目标。 */
    /* Python生成的文件可经真实C解析与业务回放。 */
    imu_ready=0U;snapshot();assert(JustFloat_Decode(wire[1],196,v,48));assert(((unsigned)v[31]&32U)!=0U);
    imu_ready=1U;
    if(argc>1) {
        FILE *fp=fopen(argv[1],"rb");int c;assert(fp);reset(10000);
        while((c=fgetc(fp))!=EOF) {uint8_t ch=(uint8_t)c;Protocol_RxDma(1,&ch,1);Protocol_Process();}fclose(fp);
        SpeedPI_ControlTick();assert(duty[0]==500.5f&&duty[1]==250.25f);ack(1,3,7,0);
    }
    for(i=0;i<2;++i) {assert(sent[i]>0);}
    reset(20000);arm(1,995,1);SpeedPI_UpdateYaw(179,0,1);
    heading_cmd(3,1,-179,0);ack(1,3,11,0);SpeedPI_ControlTick();assert(duty[0]<0&&duty[1]>0);
    snapshot();assert(JustFloat_Decode(wire[1],196,v,48));assert(v[40]==-179&&v[42]==1&&((unsigned)v[31]&64));
    heading_cmd(4,1,-179,0);ack(1,4,11,0);
    heading_cmd(5,1,170,0);ack(1,5,11,6);
    heading_cmd(6,2,90,9);ack(1,6,11,3);
    tick+=51;SpeedPI_ControlTick();assert(!SpeedPI_IsEnabled());
    reset(21000);arm(1,995,1);
    heading_cmd(3,1,90,1);ack(1,3,11,8);assert(!SpeedPI_IsEnabled());
    reset(22000);command(1,8,1,995,tick+300,0,0);
    command(1,12,2,995,tick+200,2,.15f);ack(1,2,12,0);
    command(1,12,3,995,tick+200,0,.15f);ack(1,3,12,3);
    buzz_cmd(4,22200,100);ack(1,4,13,0);assert(Buzzer_IsOn()&&!SpeedPI_IsEnabled());
    tick=22050;buzz_cmd(4,22200,100);ack(1,4,13,0);
    tick=22100;buzzer_task();assert(!Buzzer_IsOn()); /* 重复帧不能延长鸣叫。 */
    buzz_cmd(5,tick+200,10001);ack(1,5,13,3);
    buzz_cmd(6,tick+200,500);assert(Buzzer_IsOn());
    command(1,3,7,0,0,0,0);assert(Buzzer_IsOn()); /* STOP仅停车，定时响自行结束。 */
    tick+=500;buzzer_task();assert(!Buzzer_IsOn());
    reset(UINT32_MAX-10U);assert(Buzzer_SetDuration(30));tick+=29;buzzer_task();assert(Buzzer_IsOn());
    tick++;buzzer_task();assert(!Buzzer_IsOn());
    printf("PASS: %u commands, owner/STOP/session/seq/deadline/watchdog, PWM float limits, 48-channel JustFloat telemetry\n",checks);
    return 0;
}

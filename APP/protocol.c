#include "protocol.h"
#include "justfloat.h"
#include "bsp_encoder.h"
#include "filter.h"
#include "imu.h"
#include "inertial_nav.h"
#include "main.h"
#include "speed_pi.h"
#include "usart.h"
#include <math.h>
#include <string.h>

#define RX_RING_SIZE 1024U
#define TELEMETRY_BYTES (4U*(PROTOCOL_TELEMETRY_CHANNELS+1U))
typedef struct {
    uint8_t bytes[RX_RING_SIZE];
    volatile uint16_t read, write;
    volatile uint8_t fault;
    volatile uint32_t dropped;
    JustFloat_Parser parser;
    uint32_t invalid_frames;
    float ack_seq, ack_cmd, ack_status;
    uint8_t tx[TELEMETRY_BYTES];
    volatile uint8_t tx_busy;
    uint32_t tx_skipped;
} PortState;
static PortState ports[2];
static uint32_t telemetry_tick;
static uint16_t telemetry_sequence;

static UART_HandleTypeDef *PortHandle(uint8_t port)
{
    return port==PROTOCOL_PORT_HOST ? &huart3 : &huart2;
}
void Protocol_Init(void)
{
    uint8_t p;
    memset(ports,0,sizeof(ports));
    for (p=0U;p<2U;++p) {
        JustFloat_ParserInit(&ports[p].parser,PROTOCOL_COMMAND_CHANNELS);
        ports[p].ack_seq=-1.0f; ports[p].ack_status=-1.0f;
    }
    telemetry_tick=HAL_GetTick(); telemetry_sequence=0U;
}
/* ISR 仅搬运字节。解析与命令执行均留在主循环。 */
void Protocol_RxDma(uint8_t port,const uint8_t *data,uint16_t length)
{
    uint16_t i;
    PortState *s;
    if (port>PROTOCOL_PORT_HOST || !data) { return; }
    s=&ports[port];
    if (s->fault) { s->dropped+=length; return; }
    for (i=0U;i<length;++i) {
        uint16_t next=(uint16_t)((s->write+1U)%RX_RING_SIZE);
        if (next==s->read) {
            s->dropped+=length-i; s->fault=1U; break;
        }
        s->bytes[s->write]=data[i];
        __DMB();
        s->write=next;
    }
}
void Protocol_NotifyRxError(uint8_t port)
{
    if (port<=PROTOCOL_PORT_HOST) { ports[port].fault=1U; }
}
static uint8_t ReadByte(PortState *s,uint8_t *byte)
{
    if (s->read==s->write) { return 0U; }
    *byte=s->bytes[s->read];
    __DMB();
    s->read=(uint16_t)((s->read+1U)%RX_RING_SIZE);
    return 1U;
}
static uint8_t IsInteger(float v,float max)
{
    return isfinite(v) && v>=0.0f && v<=max && v==(float)(uint32_t)v;
}
static void HandleCommand(PortState *s,const float *v)
{
    uint8_t cmd,status=PROTO_STATUS_OK;
    if (v[0]!=PROTOCOL_MAGIC || v[1]!=PROTOCOL_VERSION ||
        !IsInteger(v[2],255.0f) || !IsInteger(v[3],65535.0f)) {
        ++s->invalid_frames; return;
    }
    cmd=(uint8_t)v[2];
    /* 解码层已拒绝NaN/Inf；无参数命令的保留字段必须为0。 */
    if (cmd!=PROTO_CMD_SET_SPEED && cmd!=PROTO_CMD_SET_PI && cmd!=PROTO_CMD_SET_PWM &&
        (v[4]!=0.0f || v[5]!=0.0f)) {
        status=PROTO_STATUS_BAD_ARGUMENT;
    } else {
        switch (cmd) {
        case PROTO_CMD_HELLO:
        case PROTO_CMD_GET_STATUS:
            break;
        case PROTO_CMD_RUN:
            SpeedPI_SetEnabled(1U);
            break;
        case PROTO_CMD_STOP:
            SpeedPI_SetEnabled(0U);
            break;
        case PROTO_CMD_SET_SPEED:
            if (fabsf(v[4])>PROTOCOL_MAX_TARGET_RPM || fabsf(v[5])>PROTOCOL_MAX_TARGET_RPM) {
                status=PROTO_STATUS_BAD_ARGUMENT;
            } else if (!SpeedPI_TrySetTarget(v[4],v[5])) {
                status=PROTO_STATUS_NOT_ARMED;
            }
            break;
        case PROTO_CMD_SET_PI:
            if (v[4]<0.0f || v[4]>100.0f || v[5]<0.0f || v[5]>100.0f) {
                status=PROTO_STATUS_BAD_ARGUMENT;
            } else { SpeedPI_SetGains(v[4],v[5]); }
            break;
        case PROTO_CMD_SET_PWM:
            if (!isfinite(v[4]) || !isfinite(v[5]) ||
                v[4]<0.0f || v[4]>MOTOR_DUTY_MAX ||
                v[5]<0.0f || v[5]>MOTOR_DUTY_MAX) {
                status=PROTO_STATUS_BAD_ARGUMENT;
            } else if (!SpeedPI_TrySetPwm(v[4],v[5])) {
                status=PROTO_STATUS_NOT_ARMED;
            }
            break;
        default:
            status=PROTO_STATUS_BAD_COMMAND;
            break;
        }
    }
    /* 每口锁存最近一次ACK；固定通道，不插入短帧影响VOFA曲线。 */
    s->ack_seq=v[3]; s->ack_cmd=v[2]; s->ack_status=(float)status;
}
static float CounterFloat(uint32_t n)
{
    return (float)(n>16777215U ? 16777215U : n);
}
static void SendSnapshot(uint8_t port,uint16_t sequence)
{
    PortState *s=&ports[port];
    float ch[PROTOCOL_TELEMETRY_CHANNELS]={0};
    uint8_t i;
    uint32_t flags=SpeedPI_HasTimedOut() ? 2U : 0U;
    if (SpeedPI_IsPwmMode()) { flags|=4U; }
    uint16_t size;
    if (s->tx_busy) { ++s->tx_skipped; return; }
    ch[0]=enc_a.speed_rpm; ch[1]=enc_b.speed_rpm;
    SpeedPI_GetTarget(&ch[2],&ch[3]);
    ch[4]=imu.ax; ch[5]=imu.ay; ch[6]=imu.az;
    ch[7]=imu.gx; ch[8]=imu.gy; ch[9]=imu.gz;
    ch[10]=ComplementaryFilter_GetPitch(); ch[11]=imu.roll; ch[12]=imu.yaw_gyro;
    ch[13]=InertialNav_GetX(); ch[14]=InertialNav_GetY();
    ch[15]=InertialNav_GetVx(); ch[16]=InertialNav_GetVy();
    ch[17]=InertialNav_GetYaw(); ch[18]=InertialNav_GetYawRate();
    ch[19]=(float)HAL_GetTick()*0.001f;
    ch[20]=(float)SpeedPI_IsEnabled();
    ch[21]=s->ack_seq; ch[22]=s->ack_cmd; ch[23]=s->ack_status;
    ch[24]=CounterFloat(Protocol_GetRxErrorCount(port));
    ch[25]=CounterFloat(s->dropped); ch[26]=CounterFloat(s->tx_skipped);
    ch[27]=(float)port; ch[28]=PROTOCOL_MAGIC; ch[29]=PROTOCOL_VERSION; ch[30]=(float)sequence;
    /* +Inf与帧尾相同；异常数据置零且置flags位0，不能当有效测量。 */
    for (i=0U;i<31U;++i) {
        if (!isfinite(ch[i])) { ch[i]=0.0f; flags|=1U; }
    }
    ch[31]=(float)flags;
    size=JustFloat_Encode(ch,PROTOCOL_TELEMETRY_CHANNELS,s->tx,sizeof(s->tx));
    if (!size) { ++s->tx_skipped; return; }
    s->tx_busy=1U;
    if (HAL_UART_Transmit_IT(PortHandle(port),s->tx,size)!=HAL_OK) {
        s->tx_busy=0U; ++s->tx_skipped;
    }
}
void Protocol_SendTelemetry(void)
{
    uint16_t sequence=telemetry_sequence++;
    SendSnapshot(PROTOCOL_PORT_DEBUG,sequence);
    SendSnapshot(PROTOCOL_PORT_HOST,sequence);
}
void Protocol_Process(void)
{
    uint8_t p;
    for (p=0U;p<2U;++p) {
        PortState *s=&ports[p];
        uint16_t budget=RX_RING_SIZE;
        uint8_t byte;
        float command[PROTOCOL_COMMAND_CHANNELS];
        if (s->fault) {
            uint32_t mask=__get_PRIMASK();
            __disable_irq();
            s->read=s->write; s->fault=0U;
            if (mask==0U) { __enable_irq(); }
            s->invalid_frames+=s->parser.discarded_bytes+1U;
            JustFloat_ParserInit(&s->parser,PROTOCOL_COMMAND_CHANNELS);
        }
        while (budget-- > 0U && !s->fault && ReadByte(s,&byte)) {
            if (JustFloat_PushByte(&s->parser,byte,command)) { HandleCommand(s,command); }
        }
    }
    if ((uint32_t)(HAL_GetTick()-telemetry_tick)>=PROTOCOL_TELEM_PERIOD_MS) {
        telemetry_tick=HAL_GetTick();
        Protocol_SendTelemetry();
    }
}
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart==&huart2) { ports[PROTOCOL_PORT_DEBUG].tx_busy=0U; }
    else if (huart==&huart3) { ports[PROTOCOL_PORT_HOST].tx_busy=0U; }
}
uint32_t Protocol_GetRxErrorCount(uint8_t port)
{
    if (port>PROTOCOL_PORT_HOST) { return 0U; }
    return ports[port].invalid_frames+ports[port].parser.discarded_bytes;
}

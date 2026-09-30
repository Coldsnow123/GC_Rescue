#include "protocol.h"
#include "justfloat.h"
#include "bsp_encoder.h"
#include "filter.h"
#include "imu.h"
#include "inertial_nav.h"
#include "main.h"
#include "speed_pi.h"
#include "usart.h"
#include "duoji.h"
#include "buzzer.h"
#include <math.h>
#include <string.h>

#define RX_RING_SIZE 1024U /* 每路串口接收环形缓存容量，单位字节。 */
#define TELEMETRY_BYTES (4U*(PROTOCOL_TELEMETRY_CHANNELS+1U)) /* 48个float32加4字节尾标，共196字节。 */
typedef struct {
    uint8_t bytes[RX_RING_SIZE];
    volatile uint16_t read,write;
    volatile uint8_t fault;
    volatile uint32_t dropped;
    Compact_Parser parser;
    uint32_t invalid_frames;
    float ack_seq,ack_cmd,ack_status;
    uint8_t tx[TELEMETRY_BYTES];
    volatile uint8_t tx_busy;
    uint32_t tx_skipped;
} PortState;
static PortState ports[2];
static uint32_t telemetry_tick;
static uint16_t telemetry_sequence;
/* 单一运动控制权；协议主循环是唯一写者。TIM4独立管理到期停机。 */
static int8_t owner=-1;
static uint32_t session,claim_deadline;
#define SESSION_HISTORY_SIZE 16U /* 保存最近16个会话，防止有效期内旧会话重新取得控制权。 */
typedef struct { uint32_t id,until; } SessionHistory;
static SessionHistory history[SESSION_HISTORY_SIZE];
static uint8_t session_slot;
static uint8_t was_armed;
static Compact_Frame last_applied;

static UART_HandleTypeDef *PortHandle(uint8_t port)
{
    return port==PROTOCOL_PORT_HOST ? &huart3 : &huart2;
}
static void RetireSession(void)
{
    /* OPEN时就占住记录；停机后保留整个最大有效期窗口，满表时拒绝OPEN。 */
    if(owner>=0) { history[session_slot].until=HAL_GetTick()+MOTOR_DEADLINE_MAX_MS; }
    owner=-1; session=0U; was_armed=0U;
    memset(&last_applied,0,sizeof(last_applied));
}
static void CheckSession(void)
{
    if (SpeedPI_CommandExpired()) { SpeedPI_DisarmTimeout(); }
    if(owner>=0 && ((was_armed && !SpeedPI_IsEnabled()) ||
       (!was_armed && (int32_t)(HAL_GetTick()-claim_deadline)>=0))) { RetireSession(); }
}
void Protocol_Init(void)
{
    uint8_t p;
    buzzer_off();
    memset(ports,0,sizeof(ports));
    memset(history,0,sizeof(history));session_slot=0U;
    owner=-1;session=0U;was_armed=0U;
    memset(&last_applied,0,sizeof(last_applied));
    for(p=0U;p<2U;++p) {
        Compact_Init(&ports[p].parser);
        ports[p].ack_seq=-1.0f;ports[p].ack_status=-1.0f;
    }
    telemetry_tick=HAL_GetTick();telemetry_sequence=0U;
}
/* ISR仅搬运字节；解析和业务留在主循环。 */
void Protocol_RxDma(uint8_t port,const uint8_t *data,uint16_t length)
{
    uint16_t i;
    PortState *s;
    if(port>PROTOCOL_PORT_HOST || !data) { return; }
    s=&ports[port];
    if(s->fault) { s->dropped+=length;return; }
    for(i=0U;i<length;++i) {
        uint16_t next=(uint16_t)((s->write+1U)%RX_RING_SIZE);
        if(next==s->read) {s->dropped+=length-i;s->fault=1U;break;}
        s->bytes[s->write]=data[i];__DMB();s->write=next;
    }
}
void Protocol_NotifyRxError(uint8_t port)
{
    if(port<=PROTOCOL_PORT_HOST) {ports[port].fault=1U;}
}
static uint8_t ReadByte(PortState *s,uint8_t *byte)
{
    if(s->read==s->write) {return 0U;}
    *byte=s->bytes[s->read];__DMB();s->read=(uint16_t)((s->read+1U)%RX_RING_SIZE);return 1U;
}
static uint8_t SameFrame(const Compact_Frame *a,const Compact_Frame *b)
{
    return a->command==b->command && a->sequence==b->sequence && a->length==b->length &&
           a->flags==b->flags && memcmp(a->payload,b->payload,a->length)==0;
}
static uint8_t Execute(uint8_t port,const Compact_Frame *f)
{
    uint8_t size;
    uint32_t sid,deadline;
    int32_t remaining;
    float a=0.0f,b=0.0f;
    CheckSession();
    switch(f->command) {
    case PROTO_CMD_HELLO:case PROTO_CMD_GET_STATUS:case PROTO_CMD_STOP:size=0U;break;
    case PROTO_CMD_OPEN_SESSION:case PROTO_CMD_RUN:size=8U;break;
    case PROTO_CMD_SET_SPEED:case PROTO_CMD_SET_PI:case PROTO_CMD_SET_PWM:size=16U;break;
    case PROTO_CMD_SET_DISTANCE:case PROTO_CMD_SET_HEADING:size=24U;break;
    case PROTO_CMD_HEADING_GAINS:size=16U;break;
    case PROTO_CMD_BUZZER:size=12U;break;
    case PROTO_CMD_SERVO:size=14U;break;
    default:return PROTO_STATUS_BAD_COMMAND;
    }
    if(f->length!=size || f->flags!=0U) {return PROTO_STATUS_BAD_ARGUMENT;}
    if(f->command==PROTO_CMD_STOP) {
        SpeedPI_SetEnabled(0U);RetireSession();return PROTO_STATUS_OK;
    }
    if(f->command==PROTO_CMD_HELLO || f->command==PROTO_CMD_GET_STATUS) {return PROTO_STATUS_OK;}
    sid=Compact_ReadU32(f->payload);deadline=Compact_ReadU32(f->payload+4U);
    if(sid==0U) {return PROTO_STATUS_BAD_ARGUMENT;}
    remaining=(int32_t)(deadline-HAL_GetTick());
    if(remaining<=0 || remaining>(int32_t)MOTOR_DEADLINE_MAX_MS) {return PROTO_STATUS_EXPIRED;}
    if(f->command==PROTO_CMD_OPEN_SESSION) {
        unsigned i;
        int free_slot=-1;
        if(owner>=0) {
            if(owner==(int8_t)port && sid==session && SameFrame(f,&last_applied)) {return PROTO_STATUS_OK;}
            return PROTO_STATUS_BUSY;
        }
        if(SpeedPI_IsEnabled()) {return PROTO_STATUS_BUSY;}
        for(i=0U;i<SESSION_HISTORY_SIZE;++i) {
            if(history[i].id && (int32_t)(HAL_GetTick()-history[i].until)>=0) {history[i].id=0U;}
            if(history[i].id==sid) {return PROTO_STATUS_BAD_SESSION;}
            if(!history[i].id && free_slot<0) {free_slot=(int)i;}
        }
        if(free_slot<0) {return PROTO_STATUS_BUSY;}
        session_slot=(uint8_t)free_slot;
        history[session_slot].id=sid;history[session_slot].until=deadline;
        owner=(int8_t)port;session=sid;claim_deadline=deadline;was_armed=0U;last_applied=*f;
        return PROTO_STATUS_OK;
    }
    if(owner!=(int8_t)port || session!=sid) {return PROTO_STATUS_BAD_SESSION;}
    if(f->sequence==last_applied.sequence) {
        /* 相同帧只重报结果，不刷新deadline、不重置PI。 */
        return SameFrame(f,&last_applied) ? PROTO_STATUS_OK : PROTO_STATUS_STALE;
    }
    if(!Compact_SequenceNewer(f->sequence,last_applied.sequence)) {return PROTO_STATUS_STALE;}
    if(size==16U) {
        a=Compact_ReadFloat(f->payload+8U);b=Compact_ReadFloat(f->payload+12U);
        if(!isfinite(a)||!isfinite(b)) {return PROTO_STATUS_BAD_ARGUMENT;}
    }
    switch(f->command) {
    case PROTO_CMD_SERVO:
        if (!Duoji_Apply(f->payload[8],f->payload[9],Compact_ReadFloat(f->payload+10))) {
            return PROTO_STATUS_BAD_ARGUMENT;
        }
        /* 舵机只更新待使能会话的占用期限，不触碰轮速deadline或使能状态。 */
        if (!was_armed) { claim_deadline=deadline; }
        break;
    case PROTO_CMD_BUZZER:
        if (!Buzzer_SetDuration(Compact_ReadU32(f->payload+8U))) { return PROTO_STATUS_BAD_ARGUMENT; }
        if (!was_armed) { claim_deadline=deadline; }
        break;
    case PROTO_CMD_HEADING_GAINS:
        if (!SpeedPI_SetHeadingGains(a,b)) { return PROTO_STATUS_BAD_ARGUMENT; }
        if (!was_armed) { claim_deadline=deadline; }
        break;
    case PROTO_CMD_SET_HEADING: {
        uint8_t result=SpeedPI_TrySetHeadingUntil(Compact_ReadU32(f->payload+8U),
            Compact_ReadFloat(f->payload+12U),Compact_ReadFloat(f->payload+16U),
            Compact_ReadU32(f->payload+20U),deadline);
        if(result==HEADING_BAD_ARGUMENT) {return PROTO_STATUS_BAD_ARGUMENT;}
        if(result==HEADING_STALE) {return PROTO_STATUS_STALE;}
        if(result==HEADING_NO_SENSOR) {return PROTO_STATUS_NO_SENSOR;}
        if(result!=HEADING_ACCEPTED) {return PROTO_STATUS_NOT_ARMED;}
        break;
    }
    case PROTO_CMD_RUN:
        if(was_armed || SpeedPI_IsEnabled()) {return PROTO_STATUS_BUSY;}
        if(!SpeedPI_TryEnableUntil(deadline)) {return PROTO_STATUS_EXPIRED;}
        was_armed=1U;break;
    case PROTO_CMD_SET_SPEED:
        if(!SpeedPI_TrySetTargetUntil(a,b,deadline)) {return PROTO_STATUS_NOT_ARMED;}
        break;
    case PROTO_CMD_SET_PWM:
        if(a<0.0f||a>MOTOR_DUTY_MAX||b<0.0f||b>MOTOR_DUTY_MAX) {return PROTO_STATUS_BAD_ARGUMENT;}
        if(!SpeedPI_TrySetPwmUntil(a,b,deadline)) {return PROTO_STATUS_NOT_ARMED;}
        break;
    case PROTO_CMD_SET_DISTANCE: {
        uint32_t task_id=Compact_ReadU32(f->payload+8U);
        float da=Compact_ReadFloat(f->payload+12U),db=Compact_ReadFloat(f->payload+16U);
        float max_rpm=Compact_ReadFloat(f->payload+20U);
        uint8_t result=SpeedPI_TrySetDistanceUntil(task_id,da,db,max_rpm,deadline);
        if(result==DISTANCE_BAD_ARGUMENT) {return PROTO_STATUS_BAD_ARGUMENT;}
        if(result==DISTANCE_STALE) {return PROTO_STATUS_STALE;}
        if(result!=DISTANCE_ACCEPTED) {return PROTO_STATUS_NOT_ARMED;}
        break;
    }
    case PROTO_CMD_SET_PI:
        if(a<0.0f||a>100.0f||b<0.0f||b>100.0f) {return PROTO_STATUS_BAD_ARGUMENT;}
        SpeedPI_SetGains(a,b);break;
    default:return PROTO_STATUS_BAD_COMMAND;
    }
    last_applied=*f;
    return PROTO_STATUS_OK;
}
static void HandleCommand(uint8_t port,const Compact_Frame *frame)
{
    PortState *s=&ports[port];
    uint8_t status;
    if(s->fault) {return;}
    status=Execute(port,frame);
    /* ACK保持在21..23，不混入二进制应答。 */
    s->ack_seq=(float)frame->sequence;s->ack_cmd=(float)frame->command;s->ack_status=(float)status;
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
    if (!IMU_IsReady()) { flags|=32U; }
    if (SpeedPI_IsPwmMode()) { flags|=4U; }
    if (SpeedPI_IsPositionMode()) { flags|=8U; }
    if (SpeedPI_PositionDone()) { flags|=16U; }
    if (SpeedPI_IsHeadingMode()) { flags|=64U; }
    if (SpeedPI_HeadingDone()) { flags|=128U; }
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
    for (uint8_t id=1U;id<=2U;++id) {
        const Duoji_State *servo=Duoji_GetState(id);
        ch[31U+id]=servo->angle_deg;
        ch[33U+id]=(float)servo->pulse_us;
        ch[35U+id]=Duoji_GetMaxAngle(id);
        ch[37U+id]=(float)servo->action;
    }
    SpeedPI_GetHeadingTelemetry(&ch[40]);
    ch[44] = (float)Buzzer_IsOn();
    uint32_t yaw_age = SpeedPI_YawAgeMs();
    ch[45] = (float)(yaw_age > 65535U ? 65535U : yaw_age);
    SpeedPI_GetHeadingGains(&ch[46], &ch[47]);
    /* +Inf与帧尾相同；异常数据置零且置flags位0，不能当有效测量。 */
    for (i=0U;i<PROTOCOL_TELEMETRY_CHANNELS;++i) {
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
    CheckSession();
    /* 同一轮两口都排队OPEN时，明确优先USART3。现有owner不能被抢占。 */
    for(p=0U;p<2U;++p) {
        uint8_t port=(uint8_t)(PROTOCOL_PORT_HOST-p);
        PortState *s=&ports[port];
        uint16_t budget=RX_RING_SIZE;
        uint8_t byte;
        Compact_Frame command;
        if(s->fault) {
            uint32_t mask=__get_PRIMASK();
            __disable_irq();s->read=s->write;s->fault=0U;
            if(mask==0U) {__enable_irq();}
            if(owner==(int8_t)port) {SpeedPI_DisarmTimeout();RetireSession();}
            s->invalid_frames+=s->parser.discarded_bytes+1U;
            Compact_Init(&s->parser);
        }
        Compact_Expire(&s->parser,HAL_GetTick());
        while(!s->fault && Compact_Next(&s->parser,HAL_GetTick(),&command)) {HandleCommand(port,&command);}
        while(budget-- > 0U && !s->fault && ReadByte(s,&byte)) {
            if(Compact_Push(&s->parser,byte,HAL_GetTick(),&command)) {HandleCommand(port,&command);}
            /* 坏帧重同步可能一次恢复多条帧，不等待下一个字节才处理尾帧。 */
            while(!s->fault && Compact_Next(&s->parser,HAL_GetTick(),&command)) {HandleCommand(port,&command);}
        }
    }
    if((uint32_t)(HAL_GetTick()-telemetry_tick)>=PROTOCOL_TELEM_PERIOD_MS) {
        telemetry_tick=HAL_GetTick();Protocol_SendTelemetry();
    }
}
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if(huart==&huart2) {ports[PROTOCOL_PORT_DEBUG].tx_busy=0U;}
    else if(huart==&huart3) {ports[PROTOCOL_PORT_HOST].tx_busy=0U;}
}
uint32_t Protocol_GetRxErrorCount(uint8_t port)
{
    if(port>PROTOCOL_PORT_HOST) {return 0U;}
    return ports[port].invalid_frames+ports[port].parser.discarded_bytes;
}

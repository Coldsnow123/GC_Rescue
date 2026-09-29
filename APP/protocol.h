#ifndef C03D_PROTOCOL_H
#define C03D_PROTOCOL_H /* 头文件保护，防止重复包含。 */
#include <stdint.h>
#include "compact_frame.h"
#include "motor_config.h"
#define PROTOCOL_PORT_DEBUG 0U /* 内部端口号0，对应USART2调试口。 */
#define PROTOCOL_PORT_HOST 1U /* 内部端口号1，对应USART3电脑/鲁班猫通信口。 */
#define PROTOCOL_MAGIC 3030.0f /* 上行ch28的固定识别值，用于筛除错误帧。 */
#define PROTOCOL_VERSION 2.0f /* 上行布局v2：保留前32路，追加8路舵机目标/脉宽/配置。 */
#define PROTOCOL_TELEMETRY_CHANNELS 40U /* 上行40个float32通道，不含尾标。 */
#define PROTOCOL_TELEM_PERIOD_MS 20U /* 每路遥测发送间隔20ms，即50Hz。 */
enum { PROTO_CMD_HELLO=1U,PROTO_CMD_SET_SPEED=2U,PROTO_CMD_STOP=3U,
       PROTO_CMD_RUN=4U,PROTO_CMD_GET_STATUS=5U,PROTO_CMD_SET_PI=6U,
       PROTO_CMD_SET_PWM=7U,PROTO_CMD_OPEN_SESSION=8U,PROTO_CMD_SET_DISTANCE=9U,
       PROTO_CMD_SERVO=10U };
enum { PROTO_STATUS_OK=0U,PROTO_STATUS_BAD_COMMAND=1U,PROTO_STATUS_NOT_ARMED=2U,
       PROTO_STATUS_BAD_ARGUMENT=3U,PROTO_STATUS_BAD_SESSION=4U,
       PROTO_STATUS_EXPIRED=5U,PROTO_STATUS_STALE=6U,PROTO_STATUS_BUSY=7U };
void Protocol_Init(void);
void Protocol_Process(void);
void Protocol_RxDma(uint8_t port,const uint8_t *data,uint16_t length);
void Protocol_NotifyRxError(uint8_t port);
void Protocol_SendTelemetry(void);
uint32_t Protocol_GetRxErrorCount(uint8_t port);
#endif

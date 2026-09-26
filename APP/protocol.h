#ifndef C03D_PROTOCOL_H
#define C03D_PROTOCOL_H
#include <stdint.h>
#include "compact_frame.h"
#include "motor_config.h"
#define PROTOCOL_PORT_DEBUG 0U
#define PROTOCOL_PORT_HOST 1U
#define PROTOCOL_MAGIC 3030.0f
/* 上行版本/通道保持v1；下行版本由COMPACT_VERSION单独定义。 */
#define PROTOCOL_VERSION 1.0f
#define PROTOCOL_TELEMETRY_CHANNELS 32U
#define PROTOCOL_MAX_TARGET_RPM MOTOR_SPEED_LIMIT_RPM
#define PROTOCOL_TARGET_TTL_MAX_MS MOTOR_DEADLINE_MAX_MS
#define PROTOCOL_TELEM_PERIOD_MS 20U
enum { PROTO_CMD_HELLO=1U,PROTO_CMD_SET_SPEED=2U,PROTO_CMD_STOP=3U,
       PROTO_CMD_RUN=4U,PROTO_CMD_GET_STATUS=5U,PROTO_CMD_SET_PI=6U,
       PROTO_CMD_SET_PWM=7U,PROTO_CMD_OPEN_SESSION=8U };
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

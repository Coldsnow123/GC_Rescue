#ifndef C03D_PROTOCOL_H
#define C03D_PROTOCOL_H
#include <stdint.h>
#define PROTOCOL_PORT_DEBUG 0U
#define PROTOCOL_PORT_HOST 1U
#define PROTOCOL_MAGIC 3030.0f
#define PROTOCOL_VERSION 1.0f
#define PROTOCOL_COMMAND_CHANNELS 6U
#define PROTOCOL_TELEMETRY_CHANNELS 32U
/* 软件调试限幅，不是电机额定值。 */
#define PROTOCOL_MAX_TARGET_RPM 100.0f
#define PROTOCOL_TELEM_PERIOD_MS 20U
enum { PROTO_CMD_HELLO=1U, PROTO_CMD_SET_SPEED=2U, PROTO_CMD_STOP=3U,
       PROTO_CMD_RUN=4U, PROTO_CMD_GET_STATUS=5U, PROTO_CMD_SET_PI=6U,
       PROTO_CMD_SET_PWM=7U };
enum { PROTO_STATUS_OK=0U, PROTO_STATUS_BAD_COMMAND=1U,
       PROTO_STATUS_NOT_ARMED=2U, PROTO_STATUS_BAD_ARGUMENT=3U };
void Protocol_Init(void);
void Protocol_Process(void);
void Protocol_RxDma(uint8_t port, const uint8_t *data, uint16_t length);
void Protocol_NotifyRxError(uint8_t port);
void Protocol_SendTelemetry(void);
uint32_t Protocol_GetRxErrorCount(uint8_t port);
#endif

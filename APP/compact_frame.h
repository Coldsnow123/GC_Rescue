#ifndef C03D_COMPACT_FRAME_H
#define C03D_COMPACT_FRAME_H /* 头文件保护，防止重复包含。 */
#include <stdint.h>
#define COMPACT_VERSION 2U /* 二进制下行协议版本号2。 */
#define COMPACT_MAX_PAYLOAD 64U /* 单条下行帧的最大载荷长度，单位字节。 */
#define COMPACT_OVERHEAD 10U /* 帧头2字节、固定头6字节、CRC2字节，共10字节。 */
#define COMPACT_MAX_FRAME (COMPACT_MAX_PAYLOAD + COMPACT_OVERHEAD) /* 最大下行帧长度，用于编译期确定收发缓存大小。 */
#define COMPACT_RX_TIMEOUT_MS 50U /* 不完整下行帧的组帧超时，单位ms。 */
typedef struct {
    uint8_t command, length, flags;
    uint16_t sequence;
    uint8_t payload[COMPACT_MAX_PAYLOAD];
} Compact_Frame;
typedef struct {
    uint8_t bytes[COMPACT_MAX_FRAME];
    uint16_t used;
    uint32_t started, discarded_bytes;
} Compact_Parser;
uint16_t Compact_Crc16(const uint8_t *data, uint16_t length);
uint16_t Compact_Encode(const Compact_Frame *frame, uint8_t *out);
void Compact_Init(Compact_Parser *parser);
uint8_t Compact_Push(Compact_Parser *parser, uint8_t byte, uint32_t now, Compact_Frame *frame);
uint8_t Compact_Next(Compact_Parser *parser, uint32_t now, Compact_Frame *frame);
void Compact_Expire(Compact_Parser *parser, uint32_t now);
uint32_t Compact_ReadU32(const uint8_t *data);
void Compact_WriteU32(uint8_t *data, uint32_t value);
float Compact_ReadFloat(const uint8_t *data);
void Compact_WriteFloat(uint8_t *data, float value);
uint8_t Compact_SequenceNewer(uint16_t candidate,uint16_t previous);
#endif

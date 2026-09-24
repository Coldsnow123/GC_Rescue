#ifndef C03D_COMPACT_FRAME_H
#define C03D_COMPACT_FRAME_H
#include <stdint.h>
#define COMPACT_VERSION 2U
#define COMPACT_MAX_PAYLOAD 64U
#define COMPACT_OVERHEAD 10U
#define COMPACT_MAX_FRAME (COMPACT_MAX_PAYLOAD + COMPACT_OVERHEAD)
#define COMPACT_RX_TIMEOUT_MS 50U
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

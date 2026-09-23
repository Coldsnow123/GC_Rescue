#ifndef C30D_JUSTFLOAT_H
#define C30D_JUSTFLOAT_H
#include <stdint.h>
#define JUSTFLOAT_MAX_CHANNELS 32U
#define JUSTFLOAT_MAX_BYTES (4U * (JUSTFLOAT_MAX_CHANNELS + 1U))
typedef struct {
    uint8_t buffer[JUSTFLOAT_MAX_BYTES];
    uint16_t used, channels;
    uint32_t discarded_bytes;
} JustFloat_Parser;
uint16_t JustFloat_Encode(const float *values, uint16_t channels, uint8_t *out, uint16_t capacity);
uint8_t JustFloat_Decode(const uint8_t *frame, uint16_t size, float *values, uint16_t channels);
void JustFloat_ParserInit(JustFloat_Parser *parser, uint16_t channels);
/* 固定长度滑窗，不以 DMA 事件作为帧边界。 */
uint8_t JustFloat_PushByte(JustFloat_Parser *parser, uint8_t byte, float *values);
#endif

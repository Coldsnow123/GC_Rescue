#include "justfloat.h"
#include <float.h>
#include <math.h>
#include <string.h>
_Static_assert(sizeof(float) == 4 && FLT_RADIX == 2 && FLT_MANT_DIG == 24 &&
               FLT_MAX_EXP == 128, "JustFloat requires IEEE-754 binary32");
static const uint8_t tail[4] = {0x00U, 0x00U, 0x80U, 0x7FU};

uint16_t JustFloat_Encode(const float *values, uint16_t channels, uint8_t *out, uint16_t capacity)
{
    uint16_t i, size;
    if (!values || !out || channels == 0U || channels > JUSTFLOAT_MAX_CHANNELS) { return 0U; }
    size = (uint16_t)(4U*(channels+1U));
    if (capacity < size) { return 0U; }
    for (i = 0U; i < channels; ++i) {
        uint32_t bits;
        if (!isfinite(values[i])) { return 0U; }
        memcpy(&bits, &values[i], sizeof(bits));
        out[4U*i] = (uint8_t)bits;
        out[4U*i+1U] = (uint8_t)(bits >> 8);
        out[4U*i+2U] = (uint8_t)(bits >> 16);
        out[4U*i+3U] = (uint8_t)(bits >> 24);
    }
    memcpy(out+4U*channels, tail, sizeof(tail));
    return size;
}
uint8_t JustFloat_Decode(const uint8_t *frame, uint16_t size, float *values, uint16_t channels)
{
    uint16_t i;
    if (!frame || !values || channels == 0U || channels > JUSTFLOAT_MAX_CHANNELS ||
        size != 4U*(channels+1U) || memcmp(frame+4U*channels, tail, 4U)) { return 0U; }
    for (i = 0U; i < channels; ++i) {
        uint32_t bits = (uint32_t)frame[4U*i] | ((uint32_t)frame[4U*i+1U] << 8) |
                        ((uint32_t)frame[4U*i+2U] << 16) | ((uint32_t)frame[4U*i+3U] << 24);
        memcpy(&values[i], &bits, sizeof(bits));
        if (!isfinite(values[i])) { return 0U; }
    }
    return 1U;
}
void JustFloat_ParserInit(JustFloat_Parser *parser, uint16_t channels)
{
    memset(parser, 0, sizeof(*parser));
    if (channels <= JUSTFLOAT_MAX_CHANNELS) { parser->channels = channels; }
}
uint8_t JustFloat_PushByte(JustFloat_Parser *parser, uint8_t byte, float *values)
{
    uint16_t size;
    if (parser->channels == 0U) { return 0U; }
    size = (uint16_t)(4U*(parser->channels+1U));
    parser->buffer[parser->used++] = byte;
    if (parser->used < size) { return 0U; }
    if (JustFloat_Decode(parser->buffer, size, values, parser->channels)) {
        parser->used = 0U;
        return 1U;
    }
    memmove(parser->buffer, parser->buffer+1, size-1U);
    parser->used = (uint16_t)(size-1U);
    ++parser->discarded_bytes;
    return 0U;
}

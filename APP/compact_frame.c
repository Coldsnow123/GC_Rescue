#include "compact_frame.h"
#include <math.h>
#include <string.h>

static const uint8_t header[2]={0xA5U,0x5AU};

uint16_t Compact_Crc16(const uint8_t *data,uint16_t length)
{
    uint16_t i,bit,crc=0xFFFFU;
    for (i=0U;i<length;++i) {
        crc^=(uint16_t)data[i]<<8;
        for (bit=0U;bit<8U;++bit) {
            crc=(crc&0x8000U) ? (uint16_t)((crc<<1)^0x1021U) : (uint16_t)(crc<<1);
        }
    }
    return crc;
}
uint16_t Compact_Encode(const Compact_Frame *frame,uint8_t *out)
{
    uint16_t size,crc;
    if (!frame || !out || frame->length>COMPACT_MAX_PAYLOAD || frame->flags!=0U) { return 0U; }
    size=(uint16_t)(COMPACT_OVERHEAD+frame->length);
    memcpy(out,header,sizeof(header)); out[2]=COMPACT_VERSION; out[3]=frame->command;
    out[4]=frame->length; out[5]=frame->flags;
    out[6]=(uint8_t)frame->sequence; out[7]=(uint8_t)(frame->sequence>>8);
    if (frame->length) { memcpy(out+8U,frame->payload,frame->length); }
    crc=Compact_Crc16(out+2U,(uint16_t)(6U+frame->length));
    out[8U+frame->length]=(uint8_t)crc;
    out[9U+frame->length]=(uint8_t)(crc>>8);
    return size;
}
static void PopFront(Compact_Parser *parser,uint16_t count)
{
    if (count>=parser->used) { parser->used=0U; return; }
    memmove(parser->bytes,parser->bytes+count,(size_t)(parser->used-count));
    parser->used=(uint16_t)(parser->used-count);
}
static void Resync(Compact_Parser *parser)
{
    uint16_t i;
    for (i=1U;i+1U<parser->used;++i) {
        if (parser->bytes[i]==header[0] && parser->bytes[i+1U]==header[1]) {
            parser->discarded_bytes+=i; PopFront(parser,i); return;
        }
    }
    if (parser->used && parser->bytes[parser->used-1U]==header[0]) {
        parser->discarded_bytes+=parser->used-1U;
        parser->bytes[0]=header[0]; parser->used=1U;
    } else {
        parser->discarded_bytes+=parser->used; parser->used=0U;
    }
}
void Compact_Init(Compact_Parser *parser)
{
    if (parser) { memset(parser,0,sizeof(*parser)); }
}
void Compact_Expire(Compact_Parser *parser,uint32_t now)
{
    if (parser && parser->used && (uint32_t)(now-parser->started)>=COMPACT_RX_TIMEOUT_MS) {
        uint16_t i;
        /* 一次扫描全部已缓存候选；嵌套坏长度不能每层额外拖延STOP 50ms。 */
        for(i=1U;i+COMPACT_OVERHEAD<=parser->used;++i) {
            uint8_t *b=parser->bytes+i;
            uint16_t payload=b[4],length=(uint16_t)(payload+COMPACT_OVERHEAD);
            if(b[0]!=header[0] || b[1]!=header[1] || b[2]!=COMPACT_VERSION ||
               payload>COMPACT_MAX_PAYLOAD || b[5]!=0U || i+length>parser->used) {continue;}
            if(Compact_Crc16(b+2U,(uint16_t)(6U+payload))==
               (uint16_t)((uint16_t)b[8U+payload]|((uint16_t)b[9U+payload]<<8))) {
                parser->discarded_bytes+=i;PopFront(parser,i);parser->started=now;return;
            }
        }
        parser->discarded_bytes+=parser->used;parser->used=0U;
    }
}
uint8_t Compact_Push(Compact_Parser *parser,uint8_t byte,uint32_t now,Compact_Frame *frame)
{
    if (!parser || !frame) { return 0U; }
    Compact_Expire(parser,now);
    if (parser->used>=COMPACT_MAX_FRAME) { Resync(parser); }
    if (!parser->used) { parser->started=now; }
    parser->bytes[parser->used++]=byte;
    return Compact_Next(parser,now,frame);
}
uint8_t Compact_Next(Compact_Parser *parser,uint32_t now,Compact_Frame *frame)
{
    uint16_t payload,length,crc,expected;
    if (!parser || !frame) { return 0U; }
    for (;;) {
        if (parser->used>=1U && parser->bytes[0]!=header[0]) { Resync(parser); continue; }
        if (parser->used>=2U && parser->bytes[1]!=header[1]) { Resync(parser); continue; }
        if (parser->used<8U) { return 0U; }
        if (parser->bytes[2]!=COMPACT_VERSION || parser->bytes[4]>COMPACT_MAX_PAYLOAD || parser->bytes[5]!=0U) {
            ++parser->discarded_bytes; PopFront(parser,1U); continue;
        }
        payload=parser->bytes[4]; length=(uint16_t)(COMPACT_OVERHEAD+payload);
        if (parser->used<length) { return 0U; }
        crc=Compact_Crc16(parser->bytes+2U,(uint16_t)(6U+payload));
        expected=(uint16_t)((uint16_t)parser->bytes[8U+payload] |
                  ((uint16_t)parser->bytes[9U+payload]<<8));
        if (crc!=expected) { ++parser->discarded_bytes; PopFront(parser,1U); continue; }
        frame->command=parser->bytes[3]; frame->length=(uint8_t)payload;
        frame->flags=parser->bytes[5];
        frame->sequence=(uint16_t)((uint16_t)parser->bytes[6] | ((uint16_t)parser->bytes[7]<<8));
        if (payload) { memcpy(frame->payload,parser->bytes+8U,payload); }
        PopFront(parser,length);
        if (parser->used) { parser->started=now; }
        return 1U;
    }
}
uint32_t Compact_ReadU32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1]<<8) | ((uint32_t)data[2]<<16) | ((uint32_t)data[3]<<24);
}
void Compact_WriteU32(uint8_t *data,uint32_t value)
{
    data[0]=(uint8_t)value; data[1]=(uint8_t)(value>>8);
    data[2]=(uint8_t)(value>>16); data[3]=(uint8_t)(value>>24);
}
float Compact_ReadFloat(const uint8_t *data)
{
    uint32_t bits=Compact_ReadU32(data);
    float value;
    memcpy(&value,&bits,sizeof(value));
    return value;
}
void Compact_WriteFloat(uint8_t *data,float value)
{
    uint32_t bits;
    memcpy(&bits,&value,sizeof(bits));
    Compact_WriteU32(data,bits);
}
uint8_t Compact_SequenceNewer(uint16_t candidate,uint16_t previous)
{
    return candidate!=previous && (uint16_t)(candidate-previous)<0x8000U;
}

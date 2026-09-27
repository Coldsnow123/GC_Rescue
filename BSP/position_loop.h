#ifndef POSITION_LOOP_H
#define POSITION_LOOP_H
#include <stdint.h>

/* 编码器相对位置外环：输出rpm给速度内环，不直接写PWM。参数尚未实物整定。 */
#define POSITION_MAX_DISTANCE_M 20.0f
#define POSITION_MAX_RPM 300.0f
#define POSITION_GAIN_PER_S 2.0f
#define POSITION_TOLERANCE_M 0.003f
#define POSITION_SETTLE_RPM 5.0f
#define POSITION_SETTLE_TICKS 20U /* 5ms * 20 = 100ms */
#define POSITION_TIMEOUT_MS 30000U

typedef struct {
    int32_t origin;
    uint32_t counts_per_turn;
    float distance_m, max_rpm;
    uint8_t settled, done;
} PositionLoop;

uint8_t PositionLoop_ValidRequest(float a_m, float b_m, float max_rpm);
uint8_t PositionLoop_Begin(PositionLoop *loop, int32_t origin, uint32_t cpr,
                           float distance_m, float max_rpm);
/* count饱和/参数异常返回NAN，由控制层同时锁止两轮。done锁存后只输出0。 */
float PositionLoop_Update(PositionLoop *loop, int32_t count, float measured_rpm);
#endif

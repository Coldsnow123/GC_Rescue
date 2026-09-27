#ifndef POSITION_LOOP_H
#define POSITION_LOOP_H /* 头文件保护，防止重复包含。 */
#include <stdint.h>

/* 编码器相对位置外环：输出rpm给速度内环，不直接写PWM。参数尚未实物整定。 */
#define POSITION_TIMEOUT_MS 30000U /* 单次位置任务最多运行30秒；续期不重置此计时。 */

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

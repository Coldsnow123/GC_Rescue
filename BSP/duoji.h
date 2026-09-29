#ifndef C03D_DUOJI_H
#define C03D_DUOJI_H /* 头文件保护。 */
#include <stdint.h>

#define DUOJI1_INIT_ANGLE_DEG 90.0f /* 摄像头上电初始角度，单位°，范围0～180。 */
#define DUOJI2_INIT_ANGLE_DEG 90.0f /* 套圈上电初始角度，单位°，范围0～180。 */
#define DUOJI1_INIT_DELAY_MS 160 /* 摄像头比套圈延后开始输出的时间，单位ms；0表示同时启动。 */
#define DUOJI1_UP_ANGLE_DEG 90.0f /* 摄像头抬起角度，单位°；实测后修改。 */
#define DUOJI1_DOWN_ANGLE_DEG 90.0f /* 摄像头降落角度，单位°；实测后修改。 */
#define DUOJI2_UP_ANGLE_DEG 90.0f /* 套圈抬起角度，单位°；实测后修改。 */
#define DUOJI2_DOWN_ANGLE_DEG 90.0f /* 套圈降落角度，单位°；实测后修改。 */

typedef enum {
    DUOJI_ANGLE = 0, DUOJI_UP = 1, DUOJI_DOWN = 2, DUOJI_CENTER = 3
} Duoji_Action;

typedef struct {
    float angle_deg; /* 量化目标角度，不是实际轴角；初始化等待期间为预定目标。 */
    uint16_t pulse_us; /* 目标脉宽，初始化等待期间尚未输出。 */
    uint8_t action;
} Duoji_State;

/* 1=摄像头PB15/TIM12_CH2，2=套圈PB14/TIM12_CH1。仅主循环调用。 */
uint8_t Duoji_Init(void); /* MX_TIM12_Init之后调用，输出各自初始角度；失败返回0。 */
void Duoji_Process(void); /* 主循环周期调用，非阻塞处理舵机1延迟启动。 */
uint8_t Duoji_SetAngle(uint8_t id, float angle_deg);
uint8_t Duoji_Apply(uint8_t id, uint8_t action, float angle_deg);
const Duoji_State *Duoji_GetState(uint8_t id); /* 无效编号返回空指针。 */
float Duoji_GetMaxAngle(uint8_t id);
#endif

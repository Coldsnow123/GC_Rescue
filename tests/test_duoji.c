#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "duoji.h"
#include "tim.h"
TIM_HandleTypeDef htim12;
static int fail_channel = -1;
static unsigned update_events;
static uint32_t tick;
uint32_t HAL_GetTick(void) { return tick; }
HAL_StatusTypeDef HAL_TIM_GenerateEvent(TIM_HandleTypeDef *h, uint32_t event)
{
    assert(h->compare[TIM_CHANNEL_1]==1500 && h->compare[TIM_CHANNEL_2]==0);
    assert(event==TIM_EVENTSOURCE_UPDATE);++update_events;return HAL_OK;
}
HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *h, uint32_t channel)
{
    assert(h->compare[TIM_CHANNEL_1] == 1500 && h->compare[TIM_CHANNEL_2] == 0);
    assert(update_events>0);
    if ((int)channel == fail_channel) { return HAL_ERROR; }
    h->started |= 1U << channel;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_TIM_PWM_Stop(TIM_HandleTypeDef *h, uint32_t channel)
{
    h->started &= ~(1U << channel);
    return HAL_OK;
}
int main(void)
{
    assert(!Duoji_SetAngle(1, 90));
    assert(Duoji_Init());assert(htim12.started == 3);
    assert(htim12.compare[TIM_CHANNEL_2]==0);
    assert(!Duoji_SetAngle(1,0));assert(Duoji_SetAngle(2,120));
    tick=DUOJI1_INIT_DELAY_MS-1U;Duoji_Process();assert(htim12.compare[TIM_CHANNEL_2]==0);
    unsigned events=update_events;
    tick=DUOJI1_INIT_DELAY_MS;Duoji_Process();assert(htim12.compare[TIM_CHANNEL_2]==1500);
    assert(htim12.compare[TIM_CHANNEL_1]==1833);assert(update_events==events);
    assert(Duoji_SetAngle(2,90));
    assert(Duoji_SetAngle(1, 0));assert(htim12.compare[TIM_CHANNEL_2] == 500);
    assert(htim12.compare[TIM_CHANNEL_1] == 1500);
    assert(Duoji_SetAngle(2, 180));assert(htim12.compare[TIM_CHANNEL_1] == 2500);
    assert(Duoji_SetAngle(1, 105.5f));assert(htim12.compare[TIM_CHANNEL_2] == 1672);
    assert(fabsf(Duoji_GetState(1)->angle_deg - 105.48f) < .001f);
    assert(!Duoji_SetAngle(0, 90));assert(!Duoji_SetAngle(3, 90));
    assert(!Duoji_SetAngle(1, NAN));assert(!Duoji_SetAngle(1, INFINITY));
    assert(!Duoji_SetAngle(1, -1));assert(!Duoji_SetAngle(1, 181));
    assert(!Duoji_Apply(1, DUOJI_UP, 1));assert(!Duoji_Apply(1, 4, 0));
    assert(htim12.compare[TIM_CHANNEL_2] == 1672);
    for (uint8_t action=1;action<=3;++action) {
        assert(Duoji_Apply(1, action, 0));assert(htim12.compare[TIM_CHANNEL_2]==1500);
        assert(Duoji_GetState(1)->action==action);
    }
    assert(Duoji_GetState(0)==NULL && Duoji_GetMaxAngle(3)==0);
    fail_channel=TIM_CHANNEL_1;assert(!Duoji_Init());assert(htim12.started==0);
    assert(!Duoji_SetAngle(1, 0));
    fail_channel=-1;assert(Duoji_Init());
    tick=UINT32_MAX-(DUOJI1_INIT_DELAY_MS/2U);uint32_t started=tick;assert(Duoji_Init());
    tick=started+DUOJI1_INIT_DELAY_MS-1U;Duoji_Process();assert(htim12.compare[TIM_CHANNEL_2]==0);
    tick=started+DUOJI1_INIT_DELAY_MS;Duoji_Process();assert(htim12.compare[TIM_CHANNEL_2]==1500);
    assert(Duoji_SetAngle(1,0));tick+=2000;Duoji_Process();assert(htim12.compare[TIM_CHANNEL_2]==500);
    puts("PASS: servo map/init/endpoints/quantization/invalid args/presets/start failure/nonblocking delay/wrap/one-shot");
}

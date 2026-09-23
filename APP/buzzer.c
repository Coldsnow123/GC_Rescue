#include "buzzer.h"
#include "main.h"
#include <stdint.h>

void buzzer_on(void)
{
    HAL_GPIO_WritePin(BUZ_GPIO_Port, BUZ_Pin, GPIO_PIN_SET);
}

void buzzer_off(void)
{
   HAL_GPIO_WritePin(BUZ_GPIO_Port, BUZ_Pin, GPIO_PIN_RESET);
}



void buzzer_task(void)
{

    




}
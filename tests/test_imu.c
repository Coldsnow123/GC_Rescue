#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "imu.h"
#include "i2c.h"
I2C_HandleTypeDef hi2c2;
static unsigned calls;
static int fail, wrong_id;
void HAL_Delay(uint32_t ms) { (void)ms; }
void ComplementaryFilter(float a,float g) { (void)a;(void)g; }
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef *h,uint16_t addr,uint16_t reg,uint16_t size,uint8_t *data,uint16_t n,uint32_t timeout)
{
    (void)h;(void)addr;(void)size;(void)timeout;++calls;
    if(fail) { return HAL_ERROR; }
    memset(data,0,n);
    if(reg==0) { data[0]=wrong_id?0:0xea; }
    return HAL_OK;
}
HAL_StatusTypeDef HAL_I2C_Mem_Write(I2C_HandleTypeDef *h,uint16_t addr,uint16_t reg,uint16_t size,uint8_t *data,uint16_t n,uint32_t timeout)
{
    (void)h;(void)addr;(void)reg;(void)size;(void)data;(void)n;(void)timeout;++calls;
    return fail?HAL_ERROR:HAL_OK;
}
int main(void)
{
    assert(!IMU_IsReady());fail=1;assert(!IMU_Init());assert(!IMU_IsReady());
    unsigned before=calls;for(unsigned i=0;i<100;++i) { assert(!IMU_Update()); }
    assert(calls==before); /* 启动失败不反复占用主循环I2C超时。 */
    fail=0;wrong_id=1;assert(!IMU_Init());assert(!IMU_IsReady());
    wrong_id=0;assert(IMU_Init());assert(IMU_IsReady());
    fail=1;assert(!IMU_Update());assert(!IMU_IsReady());
    fail=0;assert(IMU_Update());assert(IMU_IsReady());
    puts("PASS: IMU startup failure skips polling, wrong ID rejected, read failure/recovery status");
}

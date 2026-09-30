#include "scheduler.h"

#include "imu.h"
#include "filter.h"
#include "inertial_nav.h"
#include "buzzer.h"
#include "main.h"
#include "uart_app.h"
#include "duoji.h"
#include "speed_pi.h"
#include <math.h>

uint8_t task_num;

typedef struct {
    void (*task_func)(void);
    uint32_t rate_ms;
    uint32_t last_run;
} task_t;

static void ImuTask_Update(void)
{
    static uint32_t previous_update_ms;
    static uint8_t have_previous_update;
    static uint8_t yaw_reference_lost; /* 丢采样/饱和后不能假称开机航向仍可靠，重启重建参考。 */
    uint32_t now_ms = HAL_GetTick();
    if (IMU_Update() != 0U) {
        float dt_s = have_previous_update ?
                     (float)(uint32_t)(now_ms - previous_update_ms) * 0.001f :
                     IMU_UPDATE_PERIOD_S;
        previous_update_ms = now_ms;
        have_previous_update = 1U;
        if (dt_s > 0.05f || !isfinite(imu.gz) || fabsf(imu.gz) >= 245.0f) {
            yaw_reference_lost = 1U;
        }
        if (dt_s <= 0.0f || dt_s > 0.05f) { dt_s = IMU_UPDATE_PERIOD_S; }
        InertialNav_Update(imu.ax, imu.ay, imu.az,
                           imu.gx, imu.gy, -imu.gz,
                           ComplementaryFilter_GetPitch(), imu.roll,
                           dt_s);
        imu.yaw_gyro = InertialNav_GetYaw();
        SpeedPI_UpdateYaw(imu.yaw_gyro, InertialNav_GetYawRate(), !yaw_reference_lost);
    } else {
        SpeedPI_UpdateYaw(0.0f, 0.0f, 0U);
    }
}

static task_t scheduler_task[] = {
    {Duoji_Process, 1, 0},
    {ImuTask_Update, 5, 0},
    {UartApp_Process, 1, 0},
    {buzzer_task,20,0}
};

void scheduler_init(void)
{
    task_num = (uint8_t)(sizeof(scheduler_task) / sizeof(scheduler_task[0]));
}

void scheduler_run(void)
{
    uint8_t i;
    uint32_t now_time = HAL_GetTick();
    for (i = 0U; i < task_num; i++) 
    {
        if ((uint32_t)(now_time - scheduler_task[i].last_run) >= scheduler_task[i].rate_ms) 
        {
            scheduler_task[i].last_run = now_time;
            scheduler_task[i].task_func();
        }
    }
}

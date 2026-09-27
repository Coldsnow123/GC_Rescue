#include "speed_pi.h"
#include <math.h>

void SpeedPI_Reset(SpeedPI *pi)
{
    pi->error_last = 0.0f;
    pi->output = 0.0f;
}
void SpeedPI_Init(SpeedPI *pi, float kp, float ki, float limit)
{
    pi->kp = kp;
    pi->ki = ki;
    pi->output_limit = limit;
    SpeedPI_Reset(pi);
}

/* 增量式PI：输出单位为PWM千分比，输入单位为输出轴rpm。
 * u[k] = u[k-1] + Kp*(e[k]-e[k-1]) + Ki*e[k]
 * Ki已经包含5ms离散周期，这里不再乘dt。
 */
float SpeedPI_Update(SpeedPI *pi, float target_rpm, float measured_rpm)
{
    if (!isfinite(target_rpm) || !isfinite(measured_rpm)) {
        SpeedPI_Reset(pi);
        return 0.0f;
    }
    float error = target_rpm - measured_rpm;
    float proportional_change = pi->kp * (error - pi->error_last);
    float integral_change = pi->ki * error;
    float output = pi->output + proportional_change + integral_change;

    /* 取消目标限幅后，有限float32输入仍可能发生运算溢出。
     * 返回非有限故障标记，由控制层同时锁止两轮。 */
    if (!isfinite(error) || !isfinite(output)) {
        SpeedPI_Reset(pi);
        return NAN;
    }

    /* 只保存限幅后的输出，避免在饱和之外继续累积。 */
    if (output > pi->output_limit) { output = pi->output_limit; }
    if (output < -pi->output_limit) { output = -pi->output_limit; }
    pi->error_last = error;
    pi->output = output;
    return output;
}

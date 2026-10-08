#ifndef MOTOR_CONFIG_H
#define MOTOR_CONFIG_H /* 头文件保护，防止重复包含。 */

/* MG370霍尔版：厂商手册2026.07.28第14页；65mm轮径由用户确认。 */
#define MOTOR_GEAR_RATIO          32U /* MG370减速比32:1，用于计算输出轴每圈编码器计数。 */
#define MOTOR_ENCODER_PPR         13U /* 电机轴单路霍尔每圈13脉冲，未包含定时器倍频。 */
#define WHEEL_DIAMETER_M          0.065f /* 轮径65mm，单位m；轮子里程和线速度共同使用。 */
#define WHEEL_CIRCUMFERENCE_M     (3.14159265358979323846f * WHEEL_DIAMETER_M) /* 轮周长πd，单位m；避免各模块重复计算。 */

/* TIM4每5ms一次；最近4次脉冲求和，形成20ms滑动测速窗。 */
#define MOTOR_CONTROL_PERIOD_S   0.005f /* TIM4控制周期5ms，单位s；必须与CubeMX定时器配置一致。 */
#define ENCODER_SPEED_WINDOW      4U /* 累加最近4个采样周期，形成20ms滑动测速窗。 */

/* 按实物校准：电机极性与编码器极性是两项独立配置。 */
#define MOTOR_A_DIRECTION         1 /* A轮驱动极性，取+1或-1；当前正向对应PB8。 */
#define MOTOR_B_DIRECTION         1 /* 逻辑B轮驱动极性，取+1或-1；当前接MOTORD。 */
/* 2026-09-27实测：A正PWM时TIM2递减；反转反馈使正驱动对应正rpm。 */
#define ENCODER_A_DIRECTION      -1 /* A轮反馈极性；实测正驱动计数递减，因此取-1。 */
#define ENCODER_B_DIRECTION       1 /* 逻辑B轮反馈极性；D接口方向仍须实物确认。 */

/* AT8236：运行时用驱动/刹车慢衰减；停车先限时11制动，再释放到00。 */
#define MOTOR_PWM_SLOW_DECAY       1 /* 编译选择AT8236慢衰减：1启用，0用快衰减；STOP使用独立限时制动。 */

#define MOTOR_STOP_BRAKE_MAX_MS   150U /* 普通停车电气制动最长150ms；非阻塞，到时释放，不做永久驻车。 */

/* 低速调试起点，未经带载整定；Ki为每个5ms周期的离散积分系数。 */
#define MOTOR_DEFAULT_KP          2.0f /* 速度PI比例系数初值，输出单位为PWM千分比。 */
#define MOTOR_DEFAULT_KI          0.05f /* 速度PI每5ms的离散积分系数，计算时不再乘采样时间。 */
/* 速度目标无业务幅度限制；输出仍受PWM物理范围限制。 */
#define MOTOR_SPEED_PWM_LIMIT     999.0f /* 速度PI输出幅度上限999‰；不是rpm上限。 */
#define MOTOR_COMMAND_TIMEOUT_MS 500U /* 本地运动命令的后备失联时间，单位ms。 */
#define MOTOR_DEADLINE_MAX_MS     400U /* 串口命令允许的最大剩余有效期，单位ms。 */

#if (MOTOR_A_DIRECTION != 1 && MOTOR_A_DIRECTION != -1) || \
    (MOTOR_B_DIRECTION != 1 && MOTOR_B_DIRECTION != -1) || \
    (ENCODER_A_DIRECTION != 1 && ENCODER_A_DIRECTION != -1) || \
    (ENCODER_B_DIRECTION != 1 && ENCODER_B_DIRECTION != -1)
#error "Motor and encoder directions must be +1 or -1"
#endif
#endif

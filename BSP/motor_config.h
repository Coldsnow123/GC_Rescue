#ifndef MOTOR_CONFIG_H
#define MOTOR_CONFIG_H

/* MG370霍尔版：厂商手册2026.07.28第14页；65mm轮径由用户确认。 */
#define MOTOR_GEAR_RATIO          32U
#define MOTOR_ENCODER_PPR         13U
#define MOTOR_RATED_VOLTAGE_V     12.0f
#define MOTOR_RATED_SPEED_RPM     260.0f
#define MOTOR_NO_LOAD_SPEED_RPM   300.0f
#define WHEEL_DIAMETER_M          0.065f
#define WHEEL_CIRCUMFERENCE_M     (3.14159265358979323846f * WHEEL_DIAMETER_M)

/* TIM4每5ms一次；最近4次脉冲求和，形成20ms滑动测速窗。 */
#define MOTOR_CONTROL_PERIOD_S   0.005f
#define ENCODER_SPEED_WINDOW      4U

/* 按实物校准：电机极性与编码器极性是两项独立配置。 */
#define MOTOR_A_DIRECTION         1
#define MOTOR_B_DIRECTION         1
/* 2026-09-27实测：A正PWM时TIM2递减；反转反馈使正驱动对应正rpm。 */
#define ENCODER_A_DIRECTION      -1
#define ENCODER_B_DIRECTION       1

/* AT8236：运行时用驱动/刹车慢衰减；零目标仍为00滑行停机。 */
#define MOTOR_PWM_SLOW_DECAY       1

/* 低速调试起点，未经带载整定；Ki为每个5ms周期的离散积分系数。 */
#define MOTOR_DEFAULT_KP          2.0f
#define MOTOR_DEFAULT_KI          0.05f
#define MOTOR_SPEED_LIMIT_RPM     100.0f
#define MOTOR_SPEED_PWM_LIMIT     999.0f
#define MOTOR_COMMAND_TIMEOUT_MS 500U
#define MOTOR_DEADLINE_MAX_MS     400U

#if (MOTOR_A_DIRECTION != 1 && MOTOR_A_DIRECTION != -1) || \
    (MOTOR_B_DIRECTION != 1 && MOTOR_B_DIRECTION != -1) || \
    (ENCODER_A_DIRECTION != 1 && ENCODER_A_DIRECTION != -1) || \
    (ENCODER_B_DIRECTION != 1 && ENCODER_B_DIRECTION != -1)
#error "Motor and encoder directions must be +1 or -1"
#endif
#endif

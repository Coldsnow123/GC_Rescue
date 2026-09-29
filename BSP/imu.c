#include "imu.h"
#include "filter.h"
#include "i2c.h"
#include "math.h"

IMU_Data imu;
static uint8_t initialized;
static uint8_t healthy;

static HAL_StatusTypeDef icm_read(uint8_t reg, uint8_t *data, uint16_t len) {
    return HAL_I2C_Mem_Read(&hi2c2, ICM_ADDR<<1, reg,
                            I2C_MEMADD_SIZE_8BIT, data, len, 10);
}
static HAL_StatusTypeDef icm_write(uint8_t reg, uint8_t value) {
    return HAL_I2C_Mem_Write(&hi2c2, ICM_ADDR<<1, reg,
                             I2C_MEMADD_SIZE_8BIT, &value, 1, 10);
}
static HAL_StatusTypeDef icm_bank(uint8_t bank) {
    return icm_write(0x7F, bank << 4);  // REG_BANK_SEL 的 Bank 在 bit[5:4]
}

static uint8_t InitSensor(void)
{
    uint8_t who_am_i;

    /* 参照官方 ICM20948 初始化流程 */

    /* 1. 器件复位: PWR_MGMT_1 BIT7 = 1, 延时 10ms */
    if (icm_bank(0) != HAL_OK)
        return 0;
    if (icm_write(0x06, 0x81) != HAL_OK)  /* BIT7=DEVICE_RESET */
        return 0;
    HAL_Delay(10);

    /* 2. 唤醒: 选择最佳时钟源 */
    if (icm_write(0x06, 0x01) != HAL_OK)
        return 0;
    HAL_Delay(10);

    /* 3. 验证器件 ID */
    who_am_i = 0;
    if (icm_read(0x00, &who_am_i, 1) != HAL_OK)
        return 0;
    if (who_am_i != ICM_WHOAMI)  /* 期望值 0xEA */
        return 0;

    /* 4. 配置陀螺仪和加速度计 (Bank 2) */
    if (icm_bank(2) != HAL_OK)
        return 0;
    /* GYRO_SMPLRT_DIV = 0x07 (分频系数) */
    if (icm_write(0x00, 0x07) != HAL_OK)
        return 0;
    /* GYRO_CONFIG_1: DLPFCFG=3 | FS=±250dps | DLPF_EN */
    if (icm_write(0x01, 0x19) != HAL_OK)  /* 0x19 = 0001 1001 */
        return 0;
    /* ACCEL_SMPLRT_DIV_2 = 0x07 */
    if (icm_write(0x11, 0x07) != HAL_OK)
        return 0;
    /* ACCEL_CONFIG: DLPFCFG=3 | FS=±2g | DLPF_EN */
    if (icm_write(0x14, 0x19) != HAL_OK)
        return 0;

    /* 5. 回到 Bank 0 */
    if (icm_bank(0) != HAL_OK)
        return 0;
    HAL_Delay(100);

    /* 初始化互补滤波初值 */
    imu.yaw_gyro = 0.0f;
    if (IMU_Read() == 0U) { return 0U; }
    IMU_CalcAngle();

    return 1;
}

uint8_t IMU_Init(void)
{
    initialized = InitSensor();
    healthy = initialized;
    return initialized;
}

uint8_t IMU_IsReady(void)
{
    return healthy;
}

//连续读 12 字节 = 全部 6 轴
uint8_t IMU_Read(void)
{
    uint8_t buf[12];
    if (icm_bank(0) != HAL_OK ||
        icm_read(0x2D, buf, sizeof(buf)) != HAL_OK)
        return 0;

    // 大端序拼合: 高字节<<8 | 低字节
    int16_t ax=(buf[0]<<8)|buf[1], ay=(buf[2]<<8)|buf[3], az=(buf[4]<<8)|buf[5];
    int16_t gx=(buf[6]<<8)|buf[7], gy=(buf[8]<<8)|buf[9], gz=(buf[10]<<8)|buf[11];

    imu.ax = ax / ACCEL_LSB;  imu.ay = ay / ACCEL_LSB;  imu.az = az / ACCEL_LSB;
    imu.gx = gx / GYRO_LSB;   imu.gy = gy / GYRO_LSB;   imu.gz = gz / GYRO_LSB;
    return 1;
}


void IMU_CalcAngle(void)
{
    /* 坐标系: X+=右, Y+=前, Z+=上 (右手系)
     * Pitch = 绕X轴: 前倾为正 → atan2(AY, AZ)
     *          静止时 AZ≈1g, 前倾时 AY 捕获重力分量 → atan2(+Δ, ~1) > 0 ✓
     * Roll  = 绕Y轴: 左倾为正 (右手拇指指前, 四指从Z+弯向X-)
     *          atan2(AX, AZ) 把右倾算成正 → 取负号修正 */
    imu.pitch =  atan2f(imu.ay, imu.az) * 180.0f / M_PI;
    imu.roll  = -atan2f(imu.ax, imu.az) * 180.0f / M_PI;
}

uint8_t IMU_Update(void)
{
    if (!initialized) { return 0U; } /* 启动失败不在5ms任务中反复等待I2C超时。 */
    if (IMU_Read() == 0U) {
        healthy = 0U;
        return 0U;
    }
    healthy = 1U;

    IMU_CalcAngle();

    /* 互补滤波: 融合加速度角与陀螺仪角速度
     * Pitch = atan2(ay,az) → 绕 X 轴 → 用 GX 积分 */
    ComplementaryFilter(imu.pitch, imu.gx);

    /* Z 轴角速度积分 —— 仅供 VOFA 观察，无磁力计校正会漂移 */
    /* Yaw (绕Z轴): gz>0 = 左转，积分后左转为正 */
    imu.yaw_gyro += imu.gz * IMU_UPDATE_PERIOD_S;
    if (imu.yaw_gyro > 180.0f) {
        imu.yaw_gyro -= 360.0f;
    } else if (imu.yaw_gyro <= -180.0f) {
        imu.yaw_gyro += 360.0f;
    }

    return 1U;
}

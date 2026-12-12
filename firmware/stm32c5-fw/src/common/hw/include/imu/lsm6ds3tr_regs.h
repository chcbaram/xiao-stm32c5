#ifndef LSM6DS3TR_REGS_H_
#define LSM6DS3TR_REGS_H_

// LSM6DS3TR-C 레지스터 (데이터시트 DocID030071)
//
#define LSM6DS3TR_I2C_ADDR         0x6A // SA0 = GND
#define LSM6DS3TR_WHO_AM_I_VALUE   0x6A

#define LSM6DS3TR_DRDY_PULSE_CFG_G 0x0B // bit7 DRDY_PULSED
#define LSM6DS3TR_INT1_CTRL        0x0D // bit0 INT1_DRDY_XL
#define LSM6DS3TR_WHO_AM_I         0x0F
#define LSM6DS3TR_CTRL1_XL         0x10 // ODR_XL[7:4] FS_XL[3:2]
#define LSM6DS3TR_CTRL2_G          0x11 // ODR_G[7:4] FS_G[3:2] FS_125[1]
#define LSM6DS3TR_CTRL3_C          0x12 // BDU[6] IF_INC[2] SW_RESET[0]
#define LSM6DS3TR_CTRL4_C          0x13 // DRDY_MASK[3] LPF1_SEL_G[1]
#define LSM6DS3TR_CTRL6_C          0x15 // XL_HM_MODE[4] FTYPE[1:0]
#define LSM6DS3TR_CTRL7_G          0x16 // G_HM_MODE[7] HP_EN_G[6] HPM_G[5:4]
#define LSM6DS3TR_CTRL8_XL         0x17 // LPF2_XL_EN[7] HPCF_XL[6:5]
#define LSM6DS3TR_STATUS_REG       0x1E // TDA[2] GDA[1] XLDA[0]
#define LSM6DS3TR_OUT_TEMP_L       0x20 // 0x20 온도, 0x22 자이로 xyz, 0x28 가속도 xyz (14 B 연속)

#define LSM6DS3TR_CTRL3_BDU        (1 << 6)
#define LSM6DS3TR_CTRL3_IF_INC     (1 << 2)
#define LSM6DS3TR_CTRL3_SW_RESET   (1 << 0)
#define LSM6DS3TR_DRDY_PULSED      (1 << 7)
#define LSM6DS3TR_INT1_DRDY_XL     (1 << 0)

#define LSM6DS3TR_TEMP_LSB_PER_C   256 // 0 = 25 °C


// 레지스터에 들어가는 값. 이름은 ST lsm6ds3tr-c_reg.h 를 따른다
//
typedef enum
{
  LSM6DS3TR_ODR_12Hz5  = 0x1, // CTRL1_XL · CTRL2_G [7:4]
  LSM6DS3TR_ODR_26Hz   = 0x2,
  LSM6DS3TR_ODR_52Hz   = 0x3,
  LSM6DS3TR_ODR_104Hz  = 0x4,
  LSM6DS3TR_ODR_208Hz  = 0x5,
  LSM6DS3TR_ODR_416Hz  = 0x6,
  LSM6DS3TR_ODR_833Hz  = 0x7,
  LSM6DS3TR_ODR_1k66Hz = 0x8,
  LSM6DS3TR_ODR_3k33Hz = 0x9,
  LSM6DS3TR_ODR_6k66Hz = 0xA,
} lsm6ds3tr_odr_t;

typedef enum
{
  LSM6DS3TR_FS_XL_2g  = 0x0, // CTRL1_XL [3:2]
  LSM6DS3TR_FS_XL_16g = 0x1,
  LSM6DS3TR_FS_XL_4g  = 0x2,
  LSM6DS3TR_FS_XL_8g  = 0x3,
} lsm6ds3tr_fs_xl_t;

typedef enum
{
  LSM6DS3TR_FS_G_250dps  = 0x0, // CTRL2_G [3:1] = FS_G[3:2] · FS_125[1]
  LSM6DS3TR_FS_G_125dps  = 0x1,
  LSM6DS3TR_FS_G_500dps  = 0x2,
  LSM6DS3TR_FS_G_1000dps = 0x4,
  LSM6DS3TR_FS_G_2000dps = 0x6,
} lsm6ds3tr_fs_g_t;


#endif

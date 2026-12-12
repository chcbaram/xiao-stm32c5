#ifndef IMU_H_
#define IMU_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "hw_def.h"

#ifdef _USE_HW_IMU


typedef struct
{
  uint32_t time_us; // 읽은 시각 (micros)
  uint32_t drdy_us; // 마지막 INT1 데이터 준비 시각 (micros, 인터럽트에서) — 표본이 만들어진 때에 가깝다
  int16_t  acc[3];  // x y z, × acc_scale = g
  int16_t  gyro[3]; // x y z, × gyro_scale = dps
  int16_t  temp;    // × temp_scale + temp_offset = °C
} imu_raw_t;

typedef struct
{
  uint16_t odr_hz;
  uint16_t acc_fs;      // ± g
  uint16_t gyro_fs;     // ± dps
  float    acc_scale;   // g / LSB
  float    gyro_scale;  // dps / LSB
  float    temp_scale;  // °C / LSB
  float    temp_offset; // °C
} imu_config_t;

// IMU 칩 드라이버 — lcd_driver_t 와 같은 모양. 칩 파일의 xxxInitDriver() 가 채운다.
// 기본 ODR · 범위는 칩의 init 이 정하고, 받을 수 있는 값도 칩이 정한다
//
// clang-format off
typedef struct imu_driver_t_
{
  const char *p_name;

  bool  (*init)(void);
  bool  (*getId)(uint8_t *p_id);
  bool  (*setOdr)(uint16_t odr_hz);
  bool  (*setAccRange)(uint16_t fs_g);
  bool  (*setGyroRange)(uint16_t fs_dps);
  bool  (*getConfig)(imu_config_t *p_config); // 지금 설정 · 배율을 일반 단위(Hz · g · dps · °C)로
  bool  (*read)(int16_t *p_temp, int16_t *p_gyro, int16_t *p_acc);
  bool  (*setCallBack)(void (*p_func)(void)); // 데이터 준비 때 부른다 (인터럽트 문맥)
} imu_driver_t;
// clang-format on


bool     imuInit(void);
bool     imuIsInit(void);
bool     imuRead(imu_raw_t *p_raw);
bool     imuSetOdr(uint16_t odr_hz); // 칩이 고를 수 있는 값 중 odr_hz 이상인 가장 가까운 값. 실제 값은 imuGetConfig
bool     imuSetAccRange(uint16_t fs_g);
bool     imuSetGyroRange(uint16_t fs_dps);
void     imuGetConfig(imu_config_t *p_config);
uint32_t imuGetIntCount(void);                 // INT1 데이터 준비 펄스 수
bool     imuSetCallBack(void (*p_func)(void)); // INT1 데이터 준비 때 부른다 (인터럽트 문맥, 64)


#endif

#ifdef __cplusplus
}
#endif

#endif

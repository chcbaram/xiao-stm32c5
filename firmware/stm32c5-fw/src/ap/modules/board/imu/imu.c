#include "module.h"
#include "common/dev/dev.h"
#include "FreeRTOS.h"
#include "semphr.h"


#ifdef _USE_HW_IMU


/*
 * imu — 장치 모듈 IMU (61 9절, 64). hw imu (31) 의 raw 표본을 스트림 0 으로 낸다
 *
 *   INT1 데이터 준비 → hw imu 콜백 → 세마포어 → 이 스레드가 깨어 imuRead() 14 B.
 *   스트림이 켜져 있을 때만 읽는다. 채널 7 개 i16: acc x y z · gyro x y z · temp.
 *   표본 시각은 읽은 때가 아니라 INT1 시각(drdy_us) — 스레드가 늦게 깨도 표본 간격이 흔들리지 않는다.
 *   ODR · 범위는 CLI imu odr · acc · gyro 로 바꾸고(65 전까지), 바뀌면 다음 표본에서 scale · rate 를 고친다.
 *   칩을 못 찾으면 ENABLED · 스트림 없이 목록에만 올린다.
 */
#define IMU_CH_COUNT 7


static bool imuModuleInit(void);
static void imuThread(void const *arg);
static void imuDrdyIsr(void);
static void imuUpdateDesc(void);

static SemaphoreHandle_t sem_drdy;
static imu_config_t      config;

static dev_ch_t imu_ch[IMU_CH_COUNT] =
{
  {"acc_x",  "g",   0, 0},
  {"acc_y",  "g",   0, 0},
  {"acc_z",  "g",   0, 0},
  {"gyro_x", "dps", 0, 0},
  {"gyro_y", "dps", 0, 0},
  {"gyro_z", "dps", 0, 0},
  {"temp",   "°C",  0, 0},
};

static dev_stream_t imu_stream =
{
  .sample_type = DEV_SAMPLE_I16,
  .ch_count    = IMU_CH_COUNT,
  .p_ch        = imu_ch,
  .rate_hz     = 0,
};

static dev_mod_t imu_dev =
{
  .kind  = DEV_KIND_IMU,
  .inst  = 0,
  .ver   = 1,
  .flags = 0,
  .name  = "IMU",
  .pins  = {DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN}, // 보드 안 I2C 라 XIAO D 핀이 아니다
};


MODULE_DEF(imu)
{
  .name     = "imu",
  .priority = MODULE_PRI_NORMAL,
  .init     = imuModuleInit,
};




bool imuModuleInit(void)
{
  if (imuIsInit() != true)
    return devAdd(&imu_dev);

  imuUpdateDesc();
  imu_dev.flags    = DEV_MOD_HAS_STREAM | DEV_MOD_ENABLED;
  imu_dev.p_stream = &imu_stream;
  if (devAdd(&imu_dev) != true)
    return false;

  sem_drdy = xSemaphoreCreateBinary();
  if (sem_drdy == NULL)
    return false;
  if (threadCreate("imu", imuThread, NULL, _HW_DEF_THREAD_IMU_PRI, _HW_DEF_THREAD_IMU_STACK) != true)
    return false;

  imuSetCallBack(imuDrdyIsr);
  return true;
}

void imuThread(void const *arg)
{
  imu_raw_t raw;
  int16_t   sample[IMU_CH_COUNT];

  (void)arg;

  logPrintf("[OK] Thread Started : IMU\n");

  while (1)
  {
    if (xSemaphoreTake(sem_drdy, pdMS_TO_TICKS(100)) != pdTRUE)
      continue;
    if (devStreamIsOn(imu_stream.id) != true)
      continue;

    imuUpdateDesc();
    if (imuRead(&raw) != true)
      continue;

    sample[0] = raw.acc[0];
    sample[1] = raw.acc[1];
    sample[2] = raw.acc[2];
    sample[3] = raw.gyro[0];
    sample[4] = raw.gyro[1];
    sample[5] = raw.gyro[2];
    sample[6] = raw.temp;
    devStreamPush(&imu_stream, sample, raw.drdy_us);
  }
}


void imuDrdyIsr(void)
{
  BaseType_t woken = pdFALSE;


  xSemaphoreGiveFromISR(sem_drdy, &woken);
  portYIELD_FROM_ISR(woken);
}

// 설정이 바뀌었을 때만 채널 배율 · 주기를 고친다 (GUI 는 스트림을 켤 때 STREAM_DESC 를 다시 읽는다)
//
void imuUpdateDesc(void)
{
  imu_config_t cur;


  imuGetConfig(&cur);
  if (imu_stream.rate_hz != 0 && cur.odr_hz == config.odr_hz && cur.acc_fs == config.acc_fs && cur.gyro_fs == config.gyro_fs)
    return;
  config = cur;

  for (int i = 0; i < 3; i++)
  {
    imu_ch[i].scale     = config.acc_scale;
    imu_ch[3 + i].scale = config.gyro_scale;
  }
  imu_ch[6].scale    = config.temp_scale;
  imu_ch[6].offset   = config.temp_offset / config.temp_scale;
  imu_stream.rate_hz = config.odr_hz;
}

#endif

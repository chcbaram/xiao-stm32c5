#include "module.h"
#include "common/dev/dev.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include <math.h>


#ifdef _USE_HW_IMU


/*
 * imu — 장치 모듈 IMU (61 9절, 64). hw imu (31) 의 raw 표본을 스트림 0 으로 낸다
 *
 *   HW_IMU_FIFO 0 (64-1): INT1 데이터 준비 → 세마포어 → imuRead() 14 B, 표본 시각은 INT1 시각.
 *
 *   HW_IMU_FIFO 1 — 스트림을 켜면 칩 FIFO 를 켠다 (64-3): 표본 wtm 개(약 10 ms)마다 INT1 → 세마포어 → 이 스레드가 깨어
 *   imuReadFifo() 로 쌓인 것을 다 읽는다. 끄면 FIFO 도 끈다 (CLI imu noise · dump 는 데이터 준비 INT1 을 쓴다).
 *   채널 7 개 i16: acc x y z · gyro x y z · temp. 온도는 묶음마다 한 번 읽어 묶음 안 표본에 같이 넣는다.
 *
 *   표본 시각: FIFO 를 읽는 것은 이 스레드뿐이라 INT1 (수위가 wtm 에 닿은 때) 뒤 첫 읽기의 wtm-1 번째 표본이
 *   INT1 시각에 만들어진 것이다. 그 표본을 기준으로 앞뒤를 주기만큼 띄운다. 주기는 기준점 사이의 시간 / 표본 수를
 *   천천히 따라간다 (칩 ODR 은 공칭과 조금 다르다, 31). 읽는 도중 수위가 wtm 아래로 내려갔다 다시 닿으면
 *   가짜 INT1 이 생기므로, 앞 읽기가 끝난 뒤의 INT1 만 기준으로 쓴다. 기준이 없으면 앞 시각에서 이어 붙인다.
 *
 *   ODR · 범위는 파라미터 ODR · Acc range · Gyro range (GUI, dev param) 나 CLI imu odr · acc · gyro 로 바꾼다.
 *   파라미터로 바꾸면 그 자리에서 scale · rate 를 고친다 (GUI 가 바로 STREAM_DESC 를 다시 읽는다).
 *   CLI 로 바꾸면 스레드가 다음에 깨어 알아챈다. ODR 이 바뀌면 wtm 을 다시 정하고 FIFO 를 다시 켠다.
 *   칩을 못 찾으면 ENABLED · 스트림 없이 목록에만 올린다.
 */
#define IMU_CH_COUNT 7

#if HW_IMU_FIFO
#define IMU_BATCH_MS     10 // 묶음 하나의 길이 (INT1 간격)
#define IMU_READ_MAX     32 // 한 번에 읽는 표본
#define IMU_PERIOD_GAIN  0.05f
#define IMU_PERIOD_RANGE 0.05f // 잰 주기가 공칭에서 이만큼 넘게 벗어나면 버린다

typedef struct
{
  uint16_t wtm;        // 0 = FIFO 끔
  uint16_t odr_hz;     // FIFO 를 켠 때의 ODR
  float    period_us;  // 표본 간격 (잰 값)
  bool     has_time;   // next_us 가 맞다
  uint32_t next_us;    // 다음 표본 시각
  uint32_t sample_idx; // FIFO 를 켠 뒤 읽은 표본 수
  bool     has_anchor;
  uint32_t anchor_idx; // 기준 표본 번호 · 시각
  uint32_t anchor_us;
  uint32_t int_cnt;     // 앞 읽기 때의 INT1 수
  uint32_t read_end_us; // 앞 읽기가 끝난 시각
  uint32_t anchor_cnt;  // 시험용 — 기준을 잡은 수
  uint32_t skip_cnt;    // 가짜 INT1 로 본 수
  uint32_t overrun_cnt;
} imu_fifo_state_t;
#endif


static bool imuModuleInit(void);
static void imuThread(void const *arg);
static void imuDrdyIsr(void);
static bool imuUpdateDesc(void);
static bool imuParamGetOdr(dev_value_t *p_value);
static bool imuParamSetOdr(dev_value_t *p_value);
static bool imuParamGetAcc(dev_value_t *p_value);
static bool imuParamSetAcc(dev_value_t *p_value);
static bool imuParamGetGyro(dev_value_t *p_value);
static bool imuParamSetGyro(dev_value_t *p_value);
static int  imuFindIndex(const uint16_t *p_tbl, int cnt, uint16_t value);
#if HW_IMU_FIFO
static void imuFifoStart(void);
static void imuFifoStop(void);
static void imuFifoRead(void);
static void cliCmd(cli_args_t *args);
#else
static void imuDrdyRead(void);
#endif

static SemaphoreHandle_t sem_drdy;
static imu_config_t      config;
#if HW_IMU_FIFO
static imu_fifo_state_t fifo;
static imu_sample_t     fifo_buf[IMU_READ_MAX];
#endif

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

// 파라미터 선택지 — 스트림으로 받을 수 있는 ODR 만 (3330 Hz 이상은 I2C 가 못 따라간다, 64-3)
static const uint16_t odr_tbl[]  = {12, 26, 52, 104, 208, 416, 833, 1660};
static const uint16_t acc_tbl[]  = {2, 4, 8, 16};
static const uint16_t gyro_tbl[] = {125, 250, 500, 1000, 2000};

// clang-format off
static const dev_param_t imu_param[] =
{
  {DEV_PARAM_ENUM, 0, 0, "ODR",        "Hz",  0, 7, 1, "12|26|52|104|208|416|833|1660", imuParamGetOdr,  imuParamSetOdr },
  {DEV_PARAM_ENUM, 0, 0, "Acc range",  "g",   0, 3, 1, "2|4|8|16",                      imuParamGetAcc,  imuParamSetAcc },
  {DEV_PARAM_ENUM, 0, 0, "Gyro range", "dps", 0, 4, 1, "125|250|500|1000|2000",         imuParamGetGyro, imuParamSetGyro},
};
// clang-format on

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
  imu_dev.flags       = DEV_MOD_HAS_STREAM | DEV_MOD_HAS_PARAM | DEV_MOD_ENABLED;
  imu_dev.p_stream    = &imu_stream;
  imu_dev.p_param     = imu_param;
  imu_dev.param_count = sizeof(imu_param) / sizeof(imu_param[0]);
  if (devAdd(&imu_dev) != true)
    return false;

  sem_drdy = xSemaphoreCreateBinary();
  if (sem_drdy == NULL)
    return false;
  if (threadCreate("imu", imuThread, NULL, _HW_DEF_THREAD_IMU_PRI, _HW_DEF_THREAD_IMU_STACK) != true)
    return false;

  imuSetCallBack(imuDrdyIsr);
#if HW_IMU_FIFO
  cliAdd("imu_mod", cliCmd);
#endif
  return true;
}

void imuThread(void const *arg)
{
  (void)arg;

  logPrintf("[OK] Thread Started : IMU\n");

  while (1)
  {
    bool is_int = xSemaphoreTake(sem_drdy, pdMS_TO_TICKS(100)) == pdTRUE;

#if HW_IMU_FIFO
    if (devStreamIsOn(imu_stream.id) != true)
    {
      if (fifo.wtm != 0)
        imuFifoStop();
      continue;
    }

    imuUpdateDesc();
    if (fifo.wtm == 0 || fifo.odr_hz != config.odr_hz)
      imuFifoStart();
    imuFifoRead();
    (void)is_int;
#else
    if (is_int != true || devStreamIsOn(imu_stream.id) != true)
      continue;

    imuUpdateDesc();
    imuDrdyRead();
#endif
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
bool imuUpdateDesc(void)
{
  imu_config_t cur;


  imuGetConfig(&cur);
  if (imu_stream.rate_hz != 0 && cur.odr_hz == config.odr_hz && cur.acc_fs == config.acc_fs && cur.gyro_fs == config.gyro_fs)
    return false;
  config = cur;

  for (int i = 0; i < 3; i++)
  {
    imu_ch[i].scale     = config.acc_scale;
    imu_ch[3 + i].scale = config.gyro_scale;
  }
  imu_ch[6].scale    = config.temp_scale;
  imu_ch[6].offset   = config.temp_offset / config.temp_scale;
  imu_stream.rate_hz = config.odr_hz;
  return true;
}

#if HW_IMU_FIFO
void imuFifoStart(void)
{
  uint16_t wtm = constrain(config.odr_hz * IMU_BATCH_MS / 1000, 1, IMU_READ_MAX);


  memset(&fifo, 0, sizeof(fifo));
  fifo.odr_hz    = config.odr_hz;
  fifo.period_us = 1e6f / config.odr_hz;
  fifo.int_cnt   = imuGetIntCount();
  if (imuSetFifo(wtm))
    fifo.wtm = wtm;
  fifo.read_end_us = micros();
}

void imuFifoStop(void)
{
  imuSetFifo(0);
  fifo.wtm = 0;
}

// 쌓인 것을 다 읽는다. 한 번에 IMU_READ_MAX 를 넘게 남았으면 이어서 (수위가 wtm 아래로 내려가야 다음 INT1 이 온다)
//
void imuFifoRead(void)
{
  imu_fifo_t fifo_info;
  int16_t    sample[IMU_CH_COUNT];
  uint32_t   base_us;


  if (fifo.wtm == 0)
    return;

  do
  {
    if (!imuReadFifo(fifo_buf, IMU_READ_MAX, &fifo_info))
      return;

    if (fifo_info.overrun)
    {
      fifo.overrun_cnt++;
      fifo.has_time    = false;
      fifo.has_anchor  = false;
      fifo.int_cnt     = fifo_info.int_cnt;
      fifo.read_end_us = micros();
      return;
    }

    if (fifo_info.int_cnt != fifo.int_cnt)
    {
      if ((int32_t)(fifo_info.int_us - fifo.read_end_us) > 0)
      {
        uint32_t idx = fifo.sample_idx + fifo.wtm - 1;

        if (fifo.has_anchor && idx > fifo.anchor_idx)
        {
          float period  = (float)(fifo_info.int_us - fifo.anchor_us) / (idx - fifo.anchor_idx);
          float nominal = 1e6f / config.odr_hz;

          if (fabsf(period - nominal) < nominal * IMU_PERIOD_RANGE)
            fifo.period_us += (period - fifo.period_us) * IMU_PERIOD_GAIN;
        }
        fifo.has_anchor = true;
        fifo.anchor_idx = idx;
        fifo.anchor_us  = fifo_info.int_us;
        fifo.next_us    = fifo_info.int_us - (uint32_t)lroundf((fifo.wtm - 1) * fifo.period_us);
        fifo.has_time   = true;
        fifo.anchor_cnt++;
      }
      else
      {
        fifo.skip_cnt++;
      }
      fifo.int_cnt = fifo_info.int_cnt;
    }

    if (fifo_info.count > 0 && !fifo.has_time)
    {
      fifo.next_us  = micros() - (uint32_t)lroundf(fifo_info.count * fifo.period_us);
      fifo.has_time = true;
    }

    base_us = fifo.next_us;
    for (uint16_t i = 0; i < fifo_info.count; i++)
    {
      sample[0] = fifo_buf[i].acc[0];
      sample[1] = fifo_buf[i].acc[1];
      sample[2] = fifo_buf[i].acc[2];
      sample[3] = fifo_buf[i].gyro[0];
      sample[4] = fifo_buf[i].gyro[1];
      sample[5] = fifo_buf[i].gyro[2];
      sample[6] = fifo_info.temp;
      devStreamPush(&imu_stream, sample, base_us + (uint32_t)lroundf(i * fifo.period_us));
    }
    fifo.next_us      = base_us + (uint32_t)lroundf(fifo_info.count * fifo.period_us);
    fifo.sample_idx  += fifo_info.count;
    fifo.read_end_us  = micros();
  } while (fifo_info.level > fifo_info.count);
}

#else
void imuDrdyRead(void)
{
  imu_raw_t raw;
  int16_t   sample[IMU_CH_COUNT];


  if (imuRead(&raw) != true)
    return;

  sample[0] = raw.acc[0];
  sample[1] = raw.acc[1];
  sample[2] = raw.acc[2];
  sample[3] = raw.gyro[0];
  sample[4] = raw.gyro[1];
  sample[5] = raw.gyro[2];
  sample[6] = raw.temp;
  devStreamPush(&imu_stream, sample, raw.drdy_us);
}
#endif

bool imuParamGetOdr(dev_value_t *p_value)
{
  p_value->i = imuFindIndex(odr_tbl, sizeof(odr_tbl) / sizeof(odr_tbl[0]), config.odr_hz);
  return p_value->i >= 0;
}

bool imuParamSetOdr(dev_value_t *p_value)
{
  if (p_value->i < 0 || p_value->i >= (int)(sizeof(odr_tbl) / sizeof(odr_tbl[0])))
    return false;
  if (!imuSetOdr(odr_tbl[p_value->i]))
    return false;
  imuUpdateDesc();
  return imuParamGetOdr(p_value);
}

bool imuParamGetAcc(dev_value_t *p_value)
{
  p_value->i = imuFindIndex(acc_tbl, sizeof(acc_tbl) / sizeof(acc_tbl[0]), config.acc_fs);
  return p_value->i >= 0;
}

bool imuParamSetAcc(dev_value_t *p_value)
{
  if (p_value->i < 0 || p_value->i >= (int)(sizeof(acc_tbl) / sizeof(acc_tbl[0])))
    return false;
  if (!imuSetAccRange(acc_tbl[p_value->i]))
    return false;
  imuUpdateDesc();
  return imuParamGetAcc(p_value);
}

bool imuParamGetGyro(dev_value_t *p_value)
{
  p_value->i = imuFindIndex(gyro_tbl, sizeof(gyro_tbl) / sizeof(gyro_tbl[0]), config.gyro_fs);
  return p_value->i >= 0;
}

bool imuParamSetGyro(dev_value_t *p_value)
{
  if (p_value->i < 0 || p_value->i >= (int)(sizeof(gyro_tbl) / sizeof(gyro_tbl[0])))
    return false;
  if (!imuSetGyroRange(gyro_tbl[p_value->i]))
    return false;
  imuUpdateDesc();
  return imuParamGetGyro(p_value);
}

// CLI 로 표에 없는 값(3330 Hz 등)을 골랐으면 -1
int imuFindIndex(const uint16_t *p_tbl, int cnt, uint16_t value)
{
  for (int i = 0; i < cnt; i++)
  {
    if (p_tbl[i] == value)
      return i;
  }
  return -1;
}

#if HW_IMU_FIFO

void cliCmd(cli_args_t *args)
{
  if (args->argc == 1 && args->isStr(0, "info"))
  {
    cliPrintf("stream    : %s\n", devStreamIsOn(imu_stream.id) ? "on" : "off");
    cliPrintf("wtm       : %d samples (%d Hz)\n", fifo.wtm, config.odr_hz);
    cliPrintf("period    : %d.%03d us (nominal %d us)\n",
              (int)fifo.period_us, (int)(fifo.period_us * 1000) % 1000, (int)(1e6f / config.odr_hz));
    cliPrintf("samples   : %d\n", (int)fifo.sample_idx);
    cliPrintf("anchor    : %d, skip %d, overrun %d\n", (int)fifo.anchor_cnt, (int)fifo.skip_cnt, (int)fifo.overrun_cnt);
    return;
  }
  cliPrintf("imu_mod info\n");
}
#endif

#endif

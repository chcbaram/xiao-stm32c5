#include "i2c.h"


#ifdef _USE_HW_I2C
#include "cli.h"
#include "log.h"
#include "stm32_utils_i2c.h"


/*
 * I2C (31) — stm32h5-bd i2c.c 와 같은 API (i2cBegin · i2cReadBytes · i2cWriteBytes · CLI i2c)
 *
 *   HAL2 폴링. TIMINGR 은 ST 의 stm32_utils_i2c 로 커널 클럭(PCLK1)에서 구한다.
 *   채널마다 잠금 하나 — IMU 를 CLI 와 스레드가 같이 읽는다.
 *
 *   HW_I2C_DMA 1 (64-3): 스케줄러가 돈 뒤의 읽기는 MemRead_DMA 로 보내고 끝 콜백이 줄 세마포어를 기다린다 —
 *   전송 동안 CPU 를 놓아준다. 쓰기와 스케줄러 전(초기화)의 읽기는 그대로 폴링. LPDMA1 채널 0 = I2C2_RX.
 *   I2C 이벤트 · 오류 · DMA 인터럽트 우선순위 6 (FreeRTOS MAX_SYSCALL 5 아래).
 */
#ifdef _USE_HW_RTOS
#define lock(x)   xSemaphoreTake(mutex_lock[x], portMAX_DELAY)
#define unLock(x) xSemaphoreGive(mutex_lock[x])
#else
#define lock(x)
#define unLock(x)
#endif


typedef struct
{
  hal_i2c_t         instance;
  hal_i2c_handle_t *p_hi2c;

  hal_gpio_t    scl_port;
  uint32_t      scl_pin;
  hal_gpio_t    sda_port;
  uint32_t      sda_pin;
  hal_gpio_af_t af;

  const char *p_name;
} i2c_tbl_t;


#if CLI_USE(HW_I2C)
static void cliCmd(cli_args_t *args);
#endif
static void i2cGpioInit(uint8_t ch);
static void i2cClockEnable(uint8_t ch);
static bool i2cCheckRet(uint8_t ch, hal_status_t hal_ret);
#if HW_I2C_DMA
static bool i2cDmaInit(uint8_t ch);
static bool i2cDmaRead(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t length, uint32_t timeout);
static void i2cDmaDone(hal_i2c_handle_t *hi2c, bool is_ok);
#endif

static bool     is_init = false;
static bool     is_begin[I2C_MAX_CH];
static uint32_t i2c_freq[I2C_MAX_CH];
static uint32_t i2c_timing[I2C_MAX_CH];
static uint32_t i2c_errcount[I2C_MAX_CH];
static uint32_t i2c_timeout[I2C_MAX_CH];
#ifdef _USE_HW_RTOS
static SemaphoreHandle_t mutex_lock[I2C_MAX_CH];
#endif

static hal_i2c_handle_t hi2c2;
#if HW_I2C_DMA
static hal_dma_handle_t  hdma_i2c2_rx;
static SemaphoreHandle_t sem_done[I2C_MAX_CH];
static volatile bool     is_done_ok[I2C_MAX_CH];
static uint32_t          dma_cnt[I2C_MAX_CH];
static uint32_t          dma_timeout_cnt[I2C_MAX_CH];
#endif

// XIAO STM32C5 : IMU 는 I2C2, PB3 SCL · PB4 SDA (AF9), 보드에 4.7 kΩ 풀업 (01-board.md 2절)
//
static const i2c_tbl_t i2c_tbl[I2C_MAX_CH] =
{
  {HAL_I2C2, &hi2c2, HAL_GPIOB, HAL_GPIO_PIN_3, HAL_GPIOB, HAL_GPIO_PIN_4, HAL_GPIO_AF_9, "I2C2 IMU"},
};




bool i2cInit(void)
{
  for (int i = 0; i < I2C_MAX_CH; i++)
  {
#ifdef _USE_HW_RTOS
    if (mutex_lock[i] == NULL)
      mutex_lock[i] = xSemaphoreCreateMutex();
#endif
    is_begin[i]     = false;
    i2c_freq[i]     = 0;
    i2c_errcount[i] = 0;
    i2c_timeout[i]  = 10;
  }

#if CLI_USE(HW_I2C)
  cliAdd("i2c", cliCmd);
#endif

  is_init = true;
  return true;
}

bool i2cIsInit(void)
{
  return is_init;
}

bool i2cBegin(uint8_t ch, uint32_t freq_khz)
{
  hal_i2c_handle_t                     *p_hi2c = NULL;
  hal_i2c_config_t                      config;
  stm32_utils_i2c_timing_basic_config_t timing_cfg;
  uint32_t                              timing = 0;
  bool                                  ret    = false;


  if (ch >= I2C_MAX_CH)
    return false;

  p_hi2c = i2c_tbl[ch].p_hi2c;

  lock(ch);
  if (is_begin[ch])
  {
    HAL_I2C_DeInit(p_hi2c);
    is_begin[ch] = false;
  }
  unLock(ch);

  i2cReset(ch);

  lock(ch);
  i2cClockEnable(ch);
  i2cGpioInit(ch);

  if (HAL_I2C_Init(p_hi2c, i2c_tbl[ch].instance) == HAL_OK)
  {
    timing_cfg.clock_src_freq_hz = HAL_I2C_GetClockFreq(p_hi2c);
    timing_cfg.i2c_freq_hz       = freq_khz * 1000;

    if (STM32_UTILS_I2C_ComputeTimingBasic(&timing_cfg, &timing) == STM32_UTILS_I2C_OK)
    {
      config.timing          = timing;
      config.own_address1    = 0;
      config.addressing_mode = HAL_I2C_ADDRESSING_7BIT;

      if (HAL_I2C_SetConfig(p_hi2c, &config) == HAL_OK)
      {
        HAL_I2C_EnableAnalogFilter(p_hi2c);
        HAL_I2C_SetDigitalFilter(p_hi2c, 0);
        ret = true;
#if HW_I2C_DMA
        ret = i2cDmaInit(ch);
#endif
      }
    }
  }

  i2c_freq[ch]   = freq_khz;
  i2c_timing[ch] = timing;
  is_begin[ch]   = ret;
  unLock(ch);

  logPrintf("[%s] i2cBegin(%s)\n", ret ? "OK" : "E_", i2c_tbl[ch].p_name);
  logPrintf("     freq      : %d KHz, TIMINGR 0x%08X\n", (int)freq_khz, (int)timing);
  return ret;
}

bool i2cIsBegin(uint8_t ch)
{
  if (ch >= I2C_MAX_CH)
    return false;
  return is_begin[ch];
}

void i2cReset(uint8_t ch)
{
  const i2c_tbl_t  *p_tbl = &i2c_tbl[ch];
  hal_gpio_config_t gpio_config;


  lock(ch);
  i2cClockEnable(ch);

  gpio_config.mode        = HAL_GPIO_MODE_OUTPUT;
  gpio_config.pull        = HAL_GPIO_PULL_NO;
  gpio_config.speed       = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.output_type = HAL_GPIO_OUTPUT_OPENDRAIN;
  gpio_config.alternate   = HAL_GPIO_AF_0;
  gpio_config.init_state  = HAL_GPIO_PIN_SET;
  HAL_GPIO_Init(p_tbl->scl_port, p_tbl->scl_pin, &gpio_config);
  HAL_GPIO_Init(p_tbl->sda_port, p_tbl->sda_pin, &gpio_config);
  delayUs(5);

  for (int i = 0; i < 9; i++)
  {
    HAL_GPIO_WritePin(p_tbl->scl_port, p_tbl->scl_pin, HAL_GPIO_PIN_RESET);
    delayUs(5);
    HAL_GPIO_WritePin(p_tbl->scl_port, p_tbl->scl_pin, HAL_GPIO_PIN_SET);
    delayUs(5);
  }

  // STOP: SCL High 에서 SDA Low → High
  HAL_GPIO_WritePin(p_tbl->scl_port, p_tbl->scl_pin, HAL_GPIO_PIN_RESET);
  delayUs(5);
  HAL_GPIO_WritePin(p_tbl->sda_port, p_tbl->sda_pin, HAL_GPIO_PIN_RESET);
  delayUs(5);
  HAL_GPIO_WritePin(p_tbl->scl_port, p_tbl->scl_pin, HAL_GPIO_PIN_SET);
  delayUs(5);
  HAL_GPIO_WritePin(p_tbl->sda_port, p_tbl->sda_pin, HAL_GPIO_PIN_SET);
  delayUs(5);

  if (is_begin[ch])
    i2cGpioInit(ch);
  unLock(ch);
}

bool i2cRecovery(uint8_t ch)
{
  if (ch >= I2C_MAX_CH)
    return false;
  return i2cBegin(ch, i2c_freq[ch] > 0 ? i2c_freq[ch] : 400);
}

bool i2cIsDeviceReady(uint8_t ch, uint8_t dev_addr)
{
  hal_status_t hal_ret;


  if (ch >= I2C_MAX_CH || !is_begin[ch])
    return false;

  lock(ch);
  hal_ret = HAL_I2C_MASTER_PollForSlaveReady(i2c_tbl[ch].p_hi2c, (uint32_t)dev_addr << 1, 2);
  unLock(ch);

  return hal_ret == HAL_OK;
}

bool i2cReadByte(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t timeout)
{
  return i2cReadBytes(ch, dev_addr, reg_addr, p_data, 1, timeout);
}

bool i2cReadBytes(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t length, uint32_t timeout)
{
  hal_status_t hal_ret;


  if (ch >= I2C_MAX_CH || !is_begin[ch])
    return false;

#if HW_I2C_DMA
  if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    return i2cDmaRead(ch, dev_addr, reg_addr, p_data, length, timeout);
#endif

  lock(ch);
  hal_ret = HAL_I2C_MASTER_MemRead(i2c_tbl[ch].p_hi2c,
                                   (uint32_t)dev_addr << 1,
                                   reg_addr,
                                   HAL_I2C_MEM_ADDR_8BIT,
                                   p_data,
                                   length,
                                   timeout);
  unLock(ch);

  return i2cCheckRet(ch, hal_ret);
}

bool i2cReadA16Bytes(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t length, uint32_t timeout)
{
  hal_status_t hal_ret;


  if (ch >= I2C_MAX_CH || !is_begin[ch])
    return false;

  lock(ch);
  hal_ret = HAL_I2C_MASTER_MemRead(i2c_tbl[ch].p_hi2c,
                                   (uint32_t)dev_addr << 1,
                                   reg_addr,
                                   HAL_I2C_MEM_ADDR_16BIT,
                                   p_data,
                                   length,
                                   timeout);
  unLock(ch);

  return i2cCheckRet(ch, hal_ret);
}

bool i2cWriteByte(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t data, uint32_t timeout)
{
  return i2cWriteBytes(ch, dev_addr, reg_addr, &data, 1, timeout);
}

bool i2cWriteBytes(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t length, uint32_t timeout)
{
  hal_status_t hal_ret;


  if (ch >= I2C_MAX_CH || !is_begin[ch])
    return false;

  lock(ch);
  hal_ret = HAL_I2C_MASTER_MemWrite(i2c_tbl[ch].p_hi2c,
                                    (uint32_t)dev_addr << 1,
                                    reg_addr,
                                    HAL_I2C_MEM_ADDR_8BIT,
                                    p_data,
                                    length,
                                    timeout);
  unLock(ch);

  return i2cCheckRet(ch, hal_ret);
}

bool i2cWriteA16Bytes(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t length, uint32_t timeout)
{
  hal_status_t hal_ret;


  if (ch >= I2C_MAX_CH || !is_begin[ch])
    return false;

  lock(ch);
  hal_ret = HAL_I2C_MASTER_MemWrite(i2c_tbl[ch].p_hi2c,
                                    (uint32_t)dev_addr << 1,
                                    reg_addr,
                                    HAL_I2C_MEM_ADDR_16BIT,
                                    p_data,
                                    length,
                                    timeout);
  unLock(ch);

  return i2cCheckRet(ch, hal_ret);
}

bool i2cReadData(uint8_t ch, uint16_t dev_addr, uint8_t *p_data, uint32_t length, uint32_t timeout)
{
  hal_status_t hal_ret;


  if (ch >= I2C_MAX_CH || !is_begin[ch])
    return false;

  lock(ch);
  hal_ret = HAL_I2C_MASTER_Receive(i2c_tbl[ch].p_hi2c, (uint32_t)dev_addr << 1, p_data, length, timeout);
  unLock(ch);

  return i2cCheckRet(ch, hal_ret);
}

bool i2cWriteData(uint8_t ch, uint16_t dev_addr, uint8_t *p_data, uint32_t length, uint32_t timeout)
{
  hal_status_t hal_ret;


  if (ch >= I2C_MAX_CH || !is_begin[ch])
    return false;

  lock(ch);
  hal_ret = HAL_I2C_MASTER_Transmit(i2c_tbl[ch].p_hi2c, (uint32_t)dev_addr << 1, p_data, length, timeout);
  unLock(ch);

  return i2cCheckRet(ch, hal_ret);
}

void i2cSetTimeout(uint8_t ch, uint32_t timeout)
{
  if (ch >= I2C_MAX_CH)
    return;
  i2c_timeout[ch] = timeout;
}

uint32_t i2cGetTimeout(uint8_t ch)
{
  if (ch >= I2C_MAX_CH)
    return 0;
  return i2c_timeout[ch];
}

void i2cClearErrCount(uint8_t ch)
{
  if (ch >= I2C_MAX_CH)
    return;
  i2c_errcount[ch] = 0;
}

uint32_t i2cGetErrCount(uint8_t ch)
{
  if (ch >= I2C_MAX_CH)
    return 0;
  return i2c_errcount[ch];
}

bool i2cCheckRet(uint8_t ch, hal_status_t hal_ret)
{
  if (hal_ret == HAL_OK)
    return true;

  i2c_errcount[ch]++;
  return false;
}

#if HW_I2C_DMA
// i2cBegin 마다 부른다 (I2C 를 다시 Init 하면 DMA 연결이 풀린다). DMA 채널 · 세마포어는 한 번만
//
bool i2cDmaInit(uint8_t ch)
{
  static bool                  is_dma_init = false;
  hal_dma_direct_xfer_config_t xfer;


  if (!is_dma_init)
  {
    HAL_RCC_LPDMA1_EnableClock();
    if (HAL_DMA_Init(&hdma_i2c2_rx, HAL_LPDMA1_CH0) != HAL_OK)
      return false;

    xfer.request         = HAL_LPDMA1_REQUEST_I2C2_RX;
    xfer.direction       = HAL_DMA_DIRECTION_PERIPH_TO_MEMORY;
    xfer.src_inc         = HAL_DMA_SRC_ADDR_FIXED;
    xfer.dest_inc        = HAL_DMA_DEST_ADDR_INCREMENTED;
    xfer.src_data_width  = HAL_DMA_SRC_DATA_WIDTH_BYTE;
    xfer.dest_data_width = HAL_DMA_DEST_DATA_WIDTH_BYTE;
    xfer.priority        = HAL_DMA_PRIORITY_LOW_WEIGHT_LOW;
    if (HAL_DMA_SetConfigDirectXfer(&hdma_i2c2_rx, &xfer) != HAL_OK)
      return false;

    sem_done[ch] = xSemaphoreCreateBinary();
    if (sem_done[ch] == NULL)
      return false;

    HAL_CORTEX_NVIC_SetPriority(LPDMA1_CH0_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_6, HAL_CORTEX_NVIC_SUB_PRIORITY_0);
    HAL_CORTEX_NVIC_EnableIRQ(LPDMA1_CH0_IRQn);
    HAL_CORTEX_NVIC_SetPriority(I2C2_EV_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_6, HAL_CORTEX_NVIC_SUB_PRIORITY_0);
    HAL_CORTEX_NVIC_EnableIRQ(I2C2_EV_IRQn);
    HAL_CORTEX_NVIC_SetPriority(I2C2_ERR_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_6, HAL_CORTEX_NVIC_SUB_PRIORITY_0);
    HAL_CORTEX_NVIC_EnableIRQ(I2C2_ERR_IRQn);
    is_dma_init = true;
  }

  return HAL_I2C_SetRxDMA(i2c_tbl[ch].p_hi2c, &hdma_i2c2_rx) == HAL_OK;
}

bool i2cDmaRead(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t length, uint32_t timeout)
{
  hal_status_t hal_ret;
  bool         ret = false;


  lock(ch);
  xSemaphoreTake(sem_done[ch], 0);
  hal_ret = HAL_I2C_MASTER_MemRead_DMA(i2c_tbl[ch].p_hi2c,
                                       (uint32_t)dev_addr << 1,
                                       reg_addr,
                                       HAL_I2C_MEM_ADDR_8BIT,
                                       p_data,
                                       length);
  if (hal_ret == HAL_OK)
  {
    if (xSemaphoreTake(sem_done[ch], pdMS_TO_TICKS(timeout)) == pdTRUE)
    {
      ret = is_done_ok[ch];
    }
    else
    {
      dma_timeout_cnt[ch]++;
      HAL_I2C_MASTER_Abort_IT(i2c_tbl[ch].p_hi2c, (uint32_t)dev_addr << 1);
      xSemaphoreTake(sem_done[ch], pdMS_TO_TICKS(2));
    }
  }
  dma_cnt[ch]++;
  unLock(ch);

  if (!ret)
    i2c_errcount[ch]++;
  return ret;
}

void i2cDmaDone(hal_i2c_handle_t *hi2c, bool is_ok)
{
  BaseType_t woken = pdFALSE;


  for (int i = 0; i < I2C_MAX_CH; i++)
  {
    if (i2c_tbl[i].p_hi2c == hi2c)
    {
      is_done_ok[i] = is_ok;
      xSemaphoreGiveFromISR(sem_done[i], &woken);
    }
  }
  portYIELD_FROM_ISR(woken);
}

void HAL_I2C_MASTER_MemRxCpltCallback(hal_i2c_handle_t *hi2c)
{
  i2cDmaDone(hi2c, true);
}

void HAL_I2C_ErrorCallback(hal_i2c_handle_t *hi2c)
{
  i2cDmaDone(hi2c, false);
}

void HAL_I2C_AbortCpltCallback(hal_i2c_handle_t *hi2c)
{
  i2cDmaDone(hi2c, false);
}

void I2C2_EV_IRQHandler(void)
{
  HAL_I2C_EV_IRQHandler(&hi2c2);
}

void I2C2_ERR_IRQHandler(void)
{
  HAL_I2C_ERR_IRQHandler(&hi2c2);
}

void LPDMA1_CH0_IRQHandler(void)
{
  HAL_DMA_IRQHandler(&hdma_i2c2_rx);
}
#endif

void i2cGpioInit(uint8_t ch)
{
  const i2c_tbl_t  *p_tbl = &i2c_tbl[ch];
  hal_gpio_config_t gpio_config;


  gpio_config.mode        = HAL_GPIO_MODE_ALTERNATE;
  gpio_config.pull        = HAL_GPIO_PULL_NO; // 보드 풀업
  gpio_config.speed       = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.output_type = HAL_GPIO_OUTPUT_OPENDRAIN;
  gpio_config.alternate   = p_tbl->af;
  gpio_config.init_state  = HAL_GPIO_PIN_SET;
  HAL_GPIO_Init(p_tbl->scl_port, p_tbl->scl_pin, &gpio_config);
  HAL_GPIO_Init(p_tbl->sda_port, p_tbl->sda_pin, &gpio_config);
}

void i2cClockEnable(uint8_t ch)
{
  HAL_RCC_GPIOB_EnableClock();

  switch (i2c_tbl[ch].instance)
  {
    case HAL_I2C1:
      HAL_RCC_I2C1_EnableClock();
      break;

    case HAL_I2C2:
      HAL_RCC_I2C2_EnableClock();
      break;
  }
}


#if CLI_USE(HW_I2C)
void cliCmd(cli_args_t *args)
{
  bool    ret = false;
  uint8_t ch;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    for (int i = 0; i < I2C_MAX_CH; i++)
    {
      cliPrintf("%d. %-12s begin %d, %d KHz, TIMINGR 0x%08X, kernel %d Hz, err %d\n",
                i + 1,
                i2c_tbl[i].p_name,
                is_begin[i],
                (int)i2c_freq[i],
                (int)i2c_timing[i],
                is_begin[i] ? (int)HAL_I2C_GetClockFreq(i2c_tbl[i].p_hi2c) : 0,
                (int)i2c_errcount[i]);
#if HW_I2C_DMA
      cliPrintf("   dma read %d, timeout %d\n", (int)dma_cnt[i], (int)dma_timeout_cnt[i]);
#endif
    }
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "scan"))
  {
    uint32_t dev_cnt = 0;

    ch = constrain(args->getData(1), 1, I2C_MAX_CH) - 1;

    for (int i = 0x08; i < 0x78; i++)
    {
      if (i2cIsDeviceReady(ch, i))
      {
        cliPrintf("I2C CH%d Addr 0x%02X : OK\n", ch + 1, i);
        dev_cnt++;
      }
    }
    if (dev_cnt == 0)
      cliPrintf("no found\n");
    ret = true;
  }

  if ((args->argc == 2 || args->argc == 3) && args->isStr(0, "begin"))
  {
    uint32_t freq_khz = args->argc == 3 ? args->getData(2) : 400;

    ch = constrain(args->getData(1), 1, I2C_MAX_CH) - 1;

    if (i2cBegin(ch, freq_khz))
      cliPrintf("I2C CH%d Begin OK, TIMINGR 0x%08X\n", ch + 1, (int)i2c_timing[ch]);
    else
      cliPrintf("I2C CH%d Begin Fail\n", ch + 1);
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "recovery"))
  {
    ch = constrain(args->getData(1), 1, I2C_MAX_CH) - 1;
    cliPrintf("I2C CH%d Recovery %s\n", ch + 1, i2cRecovery(ch) ? "OK" : "Fail");
    ret = true;
  }

  if (args->argc == 5 && args->isStr(0, "read"))
  {
    uint16_t dev_addr = args->getData(2);
    uint16_t reg_addr = args->getData(3);
    uint16_t length   = args->getData(4);

    ch = constrain(args->getData(1), 1, I2C_MAX_CH) - 1;

    for (int i = 0; i < length; i++)
    {
      uint8_t  data;
      uint32_t pre_time = micros();

      if (!i2cReadByte(ch, dev_addr, reg_addr + i, &data, 10))
      {
        cliPrintf("I2C CH%d - Fail\n", ch + 1);
        break;
      }
      cliPrintf("I2C CH%d - 0x%02X : 0x%02X, %d us\n", ch + 1, reg_addr + i, data, (int)(micros() - pre_time));
    }
    ret = true;
  }

  if (args->argc == 5 && args->isStr(0, "write"))
  {
    uint16_t dev_addr = args->getData(2);
    uint16_t reg_addr = args->getData(3);
    uint8_t  data     = args->getData(4);

    ch = constrain(args->getData(1), 1, I2C_MAX_CH) - 1;

    if (i2cWriteByte(ch, dev_addr, reg_addr, data, 10))
      cliPrintf("I2C CH%d - 0x%02X : 0x%02X\n", ch + 1, reg_addr, data);
    else
      cliPrintf("I2C CH%d - Fail\n", ch + 1);
    ret = true;
  }

  if (args->argc == 5 && args->isStr(0, "data"))
  {
    uint16_t dev_addr = args->getData(2);
    uint8_t  reg_addr = args->getData(3);
    uint32_t length   = constrain(args->getData(4), 1, 16);
    uint8_t  buf_data[16];
    uint8_t  buf_mem[16];
    bool     ok;

    ch = constrain(args->getData(1), 1, I2C_MAX_CH) - 1;

    ok = i2cWriteData(ch, dev_addr, &reg_addr, 1, i2cGetTimeout(ch)) && i2cReadData(ch, dev_addr, buf_data, length, i2cGetTimeout(ch)) && i2cReadBytes(ch, dev_addr, reg_addr, buf_mem, length, i2cGetTimeout(ch));
    if (ok)
    {
      for (uint32_t i = 0; i < length; i++)
        cliPrintf("I2C CH%d - 0x%02X : data 0x%02X, mem 0x%02X %s\n", ch + 1, reg_addr + i, buf_data[i], buf_mem[i], buf_data[i] == buf_mem[i] ? "" : "DIFF");
    }
    else
    {
      cliPrintf("I2C CH%d - Fail\n", ch + 1);
    }
    ret = true;
  }

  if (!ret)
  {
    cliPrintf("i2c info\n");
    cliPrintf("i2c scan     ch[1~%d]\n", I2C_MAX_CH);
    cliPrintf("i2c begin    ch[1~%d] [freq_khz]\n", I2C_MAX_CH);
    cliPrintf("i2c recovery ch[1~%d]\n", I2C_MAX_CH);
    cliPrintf("i2c read     ch dev_addr reg_addr length\n");
    cliPrintf("i2c write    ch dev_addr reg_addr data\n");
    cliPrintf("i2c data     ch dev_addr reg_addr length\n");
  }
}
#endif

#endif

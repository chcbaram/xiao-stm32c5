#include "bsp.h"
#include "hw_def.h"


static void                mpuInit(void);
static system_status_t     rccInit(void);
static system_status_t     nvicInit(void);
static void                hseInit(void);
static void                lseStart(void);
static void                microsInit(void);
static bsp_clock_t         clock_status;
static hal_icache_handle_t hICACHE;




bool bspInit(void)
{
  bool ret = true;


  HAL_Init();

  if (rccInit() != SYSTEM_OK)
  {
    ret = false;
  }
  hseInit();
  lseStart();
  clock_status.sysclk_hz = HAL_RCC_GetSYSCLKFreq();
  microsInit();

  nvicInit();
  mpuInit();

  if (HAL_ICACHE_Init(&hICACHE, HAL_ICACHE) != HAL_OK)
  {
    return false;
  }
  if (HAL_ICACHE_Start(&hICACHE, HAL_ICACHE_IT_NONE) != HAL_OK)
  {
    return false;
  }

  return ret;
}

void delay(uint32_t ms)
{
#ifdef _USE_HW_RTOS
  if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
  {
    osDelay(ms);
  }
  else
  {
    HAL_Delay(ms);
  }
#else
  HAL_Delay(ms);
#endif
}

void delayUs(uint32_t delay_us)
{
  uint32_t pre_time = micros();

  while (micros() - pre_time <= delay_us)
  {
  }
}

uint32_t millis(void)
{
  return HAL_GetTick();
}

// TIM2 (32 비트) 를 1 MHz 로 돌린 값 그대로. 레지스터 하나라 인터럽트 안에서도 어긋나지 않는다 (64)
//
uint32_t micros(void)
{
  return TIM2->CNT;
}

/*
 * micros 용 TIM2 — 32 비트 자유 계수기, 1 µs 단위 (64)
 *
 *   SysTick(millis) + VAL 로 만들던 micros 는 SysTick 보다 높은 우선순위의 인터럽트(IMU INT1) 안에서
 *   틱 처리 직전에 끼면 1 ms 뒤로 갔다 (6000 표본에 2 번). 하드웨어 계수기는 그런 틈이 없다.
 *   APB1 분주 1 이라 타이머 클럭 = PCLK1. u32 µs 라 71.6 분마다 넘친다 (예전과 같다).
 */
void microsInit(void)
{
  RCC->APB1LENR |= RCC_APB1LENR_TIM2EN;
  (void)RCC->APB1LENR;

  TIM2->CR1 = 0;
  TIM2->PSC = HAL_RCC_GetPCLK1Freq() / 1000000 - 1;
  TIM2->ARR = 0xFFFFFFFF;
  TIM2->CNT = 0;
  TIM2->EGR = TIM_EGR_UG; // PSC 를 바로 넣는다
  TIM2->SR  = 0;
  TIM2->CR1 = TIM_CR1_CEN;
}

void Error_Handler(void)
{
  __disable_irq();
  while (1)
  {
  }
}

/*
 * 시스템 클럭: HSIS 144 MHz (NUCLEO-C5A3ZG 와 같다)
 *   SYSCLK = HCLK = PCLK1/2/3 = 144 MHz, 플래시 대기 4
 *
 * TinyUF2 가 다른 클럭으로 두고 넘어올 수 있다(handoff.rcc_cfgr1 에 남는다).
 * 여기서는 그 위에서 HSIS 로 바꾼다. USB 48 MHz(HSE) · LSE 는 아래 hseInit · lseStart.
 */
system_status_t rccInit(void)
{
  if (HAL_RCC_HSIS_Enable() != HAL_OK)
  {
    return SYSTEM_CLOCK_ERROR;
  }

  hal_rcc_bus_clk_config_t config_bus;
  config_bus.hclk_prescaler  = HAL_RCC_HCLK_PRESCALER1;
  config_bus.pclk1_prescaler = HAL_RCC_PCLK_PRESCALER1;
  config_bus.pclk2_prescaler = HAL_RCC_PCLK_PRESCALER1;
  config_bus.pclk3_prescaler = HAL_RCC_PCLK_PRESCALER1;
  if (HAL_RCC_SetBusClockConfig(&config_bus) != HAL_OK)
  {
    return SYSTEM_CLOCK_ERROR;
  }

  // 주파수를 올리기 전에 대기를 늘린다
  HAL_FLASH_ITF_SetLatency(HAL_FLASH, HAL_FLASH_ITF_LATENCY_4);

  if (HAL_RCC_SetSYSCLKSource(HAL_RCC_SYSCLK_SRC_HSIS) != HAL_OK)
  {
    return SYSTEM_CLOCK_ERROR;
  }

  HAL_FLASH_ITF_SetProgrammingDelay(HAL_FLASH, HAL_FLASH_ITF_PROGRAM_DELAY_2);

  if (HAL_UpdateCoreClock() != HAL_OK)
  {
    return SYSTEM_CLOCK_ERROR;
  }

  return SYSTEM_OK;
}

/*
 * HSE 48 MHz 크리스털 (PH0 · PH1) → USB 48 MHz (CK48)
 *
 * USB FS 는 48 MHz ±0.25% 가 필요하다. 크리스털을 바로 쓰면 HSI 를 나눈 것보다 정확하다.
 * HSE 가 안 뜨면(100 ms 안에) NUCLEO 와 같은 HSIDIV3 로 물러선다 — USB 는 그래도 대개 붙는다.
 * SYSCLK 는 HSIS 144 MHz 그대로 둔다 (공장 보정 RC, NUCLEO 와 같다).
 */
void hseInit(void)
{
  if (HAL_RCC_HSE_Enable(HAL_RCC_HSE_ON) == HAL_OK)
  {
    clock_status.hse_ok   = true;
    clock_status.ck48_src = HAL_RCC_CK48_CLK_SRC_HSE;
  }
  else
  {
    clock_status.hse_ok   = false;
    clock_status.ck48_src = HAL_RCC_CK48_CLK_SRC_HSIDIV3;
    LL_RCC_HSIDIV3_Enable();
  }
  HAL_RCC_CK48_SetKernelClkSource((hal_rcc_ck48_clk_src_t)clock_status.ck48_src);
}

/*
 * LSE 32.768 kHz 크리스털 (PC14 · PC15) — RTC 용
 *
 * 처음 켤 때 1~2 초 걸릴 수 있어 기다리지 않는다. 켜기만 하고 준비는 bspLseIsReady() 로 본다.
 * 백업 도메인에 있어서 리셋을 넘어 계속 돈다. 이미 돌고 있으면 건드리지 않는다.
 */
void lseStart(void)
{
  HAL_PWR_DisableRTCDomainWriteProtection();

  if (LL_RCC_LSE_IsReady())
  {
    clock_status.lse_was_ready = true;
    clock_status.lse_started   = true;
    return;
  }

  LL_RCC_LSE_SetDriveCapability(LL_RCC_LSEDRIVE_MEDIUMHIGH);
  LL_RCC_LSE_Enable();
  clock_status.lse_started = true;
}

bool bspLseIsReady(void)
{
  bool ready = LL_RCC_LSE_IsReady() ? true : false;

  if (ready && clock_status.lse_ready_ms == 0 && !clock_status.lse_was_ready)
  {
    clock_status.lse_ready_ms = millis();
  }
  return ready;
}

const bsp_clock_t *bspGetClock(void)
{
  return &clock_status;
}

system_status_t nvicInit(void)
{
  HAL_CORTEX_NVIC_SetPriorityGrouping(HAL_CORTEX_NVIC_PRIORITY_GROUP_4);
  HAL_CORTEX_NVIC_SetPriority(PendSV_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_0, HAL_CORTEX_NVIC_SUB_PRIORITY_0);

  return SYSTEM_OK;
}

void mpuInit(void)
{
  HAL_CORTEX_MPU_Disable();

  HAL_CORTEX_MPU_SetCacheMemAttr(HAL_CORTEX_MPU_MEM_ATTR_0, HAL_CORTEX_MPU_NORMAL_MEM_NCACHEABLE);

  // 0x08FF_E000 ~ 0x08FF_FFFF (OTP · 엔지니어링 영역): 읽기 전용, 실행 금지
  hal_cortex_mpu_region_config_t region = {0};

  region.base_addr   = 0x8FFE000;
  region.limit_addr  = 0x8FFFFFF;
  region.access_attr = HAL_CORTEX_MPU_REGION_ALL_RO;
  region.exec_attr   = HAL_CORTEX_MPU_EXECUTION_ATTR_DISABLE;
  region.attr_idx    = HAL_CORTEX_MPU_MEM_ATTR_0;
  HAL_CORTEX_MPU_SetConfigRegion(HAL_CORTEX_MPU_REGION_0, &region);
  HAL_CORTEX_MPU_EnableRegion(HAL_CORTEX_MPU_REGION_0);

  HAL_CORTEX_MPU_Enable(HAL_CORTEX_MPU_HARDFAULT_NMI_DISABLE, HAL_CORTEX_MPU_ACCESS_FAULT_ONLY_PRIV);
}

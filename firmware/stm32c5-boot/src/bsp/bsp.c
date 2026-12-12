#include "bsp.h"
#include "hw_def.h"


static void mpuInit(void);
static system_status_t rccInit(void);
static system_status_t nvicInit(void);
static void hseInit(void);
static void lseStart(void);
static bsp_clock_t clock_status;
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

uint32_t micros(void)
{
  uint32_t       m0  = millis();
  __IO uint32_t  u0  = SysTick->VAL;
  uint32_t       m1  = millis();
  __IO uint32_t  u1  = SysTick->VAL;
  const uint32_t tms = SysTick->LOAD + 1;

  if (m1 != m0)
  {
    return (m1 * 1000 + ((tms - u1) * 1000) / tms);
  }
  else
  {
    return (m0 * 1000 + ((tms - u0) * 1000) / tms);
  }
}

/*
 * 앱으로 넘어가기 (42, 40 7절) — stm32h5-w6300 stm32h5-boot 처럼 bspDeInit() → 점프.
 *
 * 앱의 Reset_Handler(handoff.c)는 TinyUF2 에서 들어오는 것을 가정해 SysTick · NVIC · USB ·
 * ICACHE 를 스스로 정리하고, 클럭 · XSPI 도 처음부터 다시 설정한다. 그래도 부트로더가 켠 것은
 * 여기서 끄고 넘긴다 (앱이 VTOR 를 옮기기 전에 남은 인터럽트가 부트로더 핸들러로 가지 않게).
 * USB 는 hw 라 부르는 쪽(bootJumpFirm)이 먼저 닫는다.
 *
 * bspDeInit
 * - 인터럽트 : SysTick · NVIC 를 끄고 대기를 지운다. PRIMASK 는 막은 채로 — 앱 resetMain 이 연다
 * - ICACHE : 무효화하고 끈다 (43 이후 부트로더가 앱을 방금 썼을 수 있다)
 * - RCC 는 되돌리지 않는다 (앱이 처음부터 설정한다)
 * bspJumpToAddr
 * - MSPLIM · CONTROL : 부트로더 스택 하한이 남으면 앱 스택에서 폴트 (앱 Reset_Handler 도 푼다)
 * - VTOR · MSP · PC : 앱 벡터 [0] · [1]. MSP 를 바꾼 뒤에는 스택을 쓰지 않도록 어셈블리로
 */
void bspDeInit(void)
{
  __disable_irq();

  SysTick->CTRL = 0;
  SysTick->LOAD = 0;
  SysTick->VAL  = 0;
  SCB->ICSR     = SCB_ICSR_PENDSTCLR_Msk;

  for (uint32_t i = 0; i < sizeof(NVIC->ICER) / sizeof(NVIC->ICER[0]); i++)
  {
    NVIC->ICER[i] = 0xFFFFFFFFU;
    NVIC->ICPR[i] = 0xFFFFFFFFU;
  }
  __DSB();
  __ISB();

  if (ICACHE->CR & ICACHE_CR_EN)
  {
    uint32_t pre_time = 0;

    ICACHE->FCR  = ICACHE_FCR_CBSYENDF;
    ICACHE->CR  |= ICACHE_CR_CACHEINV;
    while ((ICACHE->SR & ICACHE_SR_BSYENDF) == 0 && pre_time < 100000U)
    {
      pre_time++;
    }
    ICACHE->CR &= ~ICACHE_CR_EN;
  }
}

void bspJumpToAddr(uint32_t vector_addr)
{
  uint32_t msp   = *(volatile uint32_t *)(vector_addr + 0);
  uint32_t entry = *(volatile uint32_t *)(vector_addr + 4);


  __disable_irq();
  __set_MSPLIM(0);
  __set_PSPLIM(0);
  __set_CONTROL(0);
  SCB->VTOR = vector_addr;
  __DSB();
  __ISB();

  __asm volatile ("msr msp, %0  \n"
                  "bx  %1       \n"
                  :
                  : "r" (msp), "r" (entry)
                  : "memory");

  while (1)
  {
  }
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

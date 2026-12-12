#include "bsp.h"
#include "hw_def.h"


static void mpuInit(void);
static system_status_t rccInit(void);
static system_status_t nvicInit(void);
static hal_icache_handle_t hICACHE;




bool bspInit(void)
{
  bool ret = true;


  HAL_Init();

  if (rccInit() != SYSTEM_OK)
  {
    ret = false;
  }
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
  HAL_Delay(ms);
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
 * 여기서는 그 위에서 HSIS 로 바꾼다. USB 48 MHz · HSE · LSE 는 21 에서.
 */
static system_status_t rccInit(void)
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

static system_status_t nvicInit(void)
{
  HAL_CORTEX_NVIC_SetPriorityGrouping(HAL_CORTEX_NVIC_PRIORITY_GROUP_4);
  HAL_CORTEX_NVIC_SetPriority(PendSV_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_0, HAL_CORTEX_NVIC_SUB_PRIORITY_0);

  return SYSTEM_OK;
}

static void mpuInit(void)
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

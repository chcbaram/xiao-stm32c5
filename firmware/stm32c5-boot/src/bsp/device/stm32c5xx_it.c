/* Includes ------------------------------------------------------------------*/
#include "bsp.h"
#include "hw_def.h"
#include "stm32c5xx_it.h"
#ifdef _USE_HW_FAULT
#include "fault.h"
#endif


/******************************************************************************/
/*           Cortex Processor Interruption and Exception Handlers          */
/******************************************************************************/
/**
  * @brief This function handles Non maskable interrupt.
  */
void NMI_Handler(void)
{
  while (1)
  {
  }
}

/**
  * @brief Cortex-M 예외 진입 시 스택된 레지스터 프레임(R0-R3,R12,LR,PC,PSR)의
  *        시작 주소를 R0 로 넘겨 faultReset() 에 전달한다.
  *        EXC_RETURN(LR) bit2 로 MSP/PSP 중 스택 사용처를 판별한다.
  */
#ifdef _USE_HW_FAULT
void HardFault_Handler_C(uint32_t *p_stack)
{
  faultReset("HardFault", p_stack);
  while (1)
  {
  }
}

void MemManage_Handler_C(uint32_t *p_stack)
{
  faultReset("MemManage", p_stack);
  while (1)
  {
  }
}

void BusFault_Handler_C(uint32_t *p_stack)
{
  faultReset("BusFault", p_stack);
  while (1)
  {
  }
}

void UsageFault_Handler_C(uint32_t *p_stack)
{
  faultReset("UsageFault", p_stack);
  while (1)
  {
  }
}

__attribute__((naked)) void HardFault_Handler(void)
{
  __asm volatile(
    "tst   lr, #4               \n"
    "ite   eq                   \n"
    "mrseq r0, msp              \n"
    "mrsne r0, psp              \n"
    "b     HardFault_Handler_C  \n"
  );
}

__attribute__((naked)) void MemManage_Handler(void)
{
  __asm volatile(
    "tst   lr, #4               \n"
    "ite   eq                   \n"
    "mrseq r0, msp              \n"
    "mrsne r0, psp              \n"
    "b     MemManage_Handler_C  \n"
  );
}

__attribute__((naked)) void BusFault_Handler(void)
{
  __asm volatile(
    "tst   lr, #4               \n"
    "ite   eq                   \n"
    "mrseq r0, msp              \n"
    "mrsne r0, psp              \n"
    "b     BusFault_Handler_C   \n"
  );
}

__attribute__((naked)) void UsageFault_Handler(void)
{
  __asm volatile(
    "tst   lr, #4               \n"
    "ite   eq                   \n"
    "mrseq r0, msp              \n"
    "mrsne r0, psp              \n"
    "b     UsageFault_Handler_C \n"
  );
}
#else
void HardFault_Handler(void)
{
  while (1)
  {
  }
}

void MemManage_Handler(void)
{
  while (1)
  {
  }
}

void BusFault_Handler(void)
{
  while (1)
  {
  }
}

void UsageFault_Handler(void)
{
  while (1)
  {
  }
}
#endif

/**
  * @brief This function handles System service call via SWI instruction.
  */
#ifndef _USE_HW_RTOS
void SVC_Handler(void)
{
}
#endif

/**
  * @brief This function handles Debug monitor.
  */
void DebugMon_Handler(void)
{
}

/**
  * @brief This function handles Pendable request for system service.
  */
#ifndef _USE_HW_RTOS
void PendSV_Handler(void)
{
}
#endif

#ifdef _USE_HW_RTOS
extern void xPortSysTickHandler(void);

/**
  * @brief System tick timer. FreeRTOS 와 HAL 이 SysTick 을 공유한다.
  *        스케줄러 시작 전에는 HAL 틱만, 시작 후에는 FreeRTOS 틱도 구동한다.
  */
void SysTick_Handler(void)
{
  HAL_IncTick();

  if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
  {
    xPortSysTickHandler();
  }
}
#else
extern void swtimerISR(void);

/**
  * @brief This function handles System tick timer.
  */
void SysTick_Handler(void)
{
  HAL_IncTick();
#ifdef _USE_HW_SWTIMER
  swtimerISR();         // 부트로더(RTOS 없음)는 SysTick 에서 바로 (앱은 FreeRTOS 틱 훅)
#endif
  HAL_CORTEX_SYSTICK_IRQHandler();
}
#endif

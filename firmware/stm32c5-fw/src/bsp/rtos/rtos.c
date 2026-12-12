#include "rtos.h"
#include "bsp.h"


// FreeRTOS 는 SysTick 을 시스템 틱으로 쓴다. HAL 도 같은 SysTick 을 쓴다
// (stm32c5xx_it.c 의 SysTick_Handler 가 HAL_IncTick() 과 xPortSysTickHandler() 를 함께 부른다).
// NUCLEO-C5A3ZG 와 같다.






void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
  static char msg[32];

  (void)xTask;
  snprintf(msg, sizeof(msg), "StackOverflow:%s", pcTaskName);
  rtosFatal(msg);
}

void vApplicationMallocFailedHook(void)
{
  rtosFatal("MallocFailed");
}

/*
 * 되돌아오지 않는 오류 (24).
 *   ① msg 를 폴트 기록(NO_INIT)에 남긴다 — faultRecord() 는 hw 의 fault.c 가 준다 (없으면 아래 약한 빈 함수)
 *   ② LED(PB12)를 약 10 Hz 로 2 초 깜박인다 (콘솔이 없어도 보이게)
 *   ③ 리셋한다. 다음 부팅에 원인 FAULT 와 기록이 찍힌다
 * 인터럽트를 끄고 레지스터를 바로 쓴다 — HAL · RTOS 상태를 믿지 않는다.
 */
void rtosFatal(const char *msg)
{
  __disable_irq();
  faultRecord(msg, NULL);
  rtosFatalBlink(2000);
  NVIC_SystemReset();
}

void rtosFatalAssert(const char *func, int line)
{
  static char msg[32];

  __disable_irq();
  snprintf(msg, sizeof(msg), "assert %s:%d", func, line);
  rtosFatal(msg);
}

__attribute__((weak)) void faultRecord(const char *p_msg, uint32_t *p_stack)
{
  (void)p_msg;
  (void)p_stack;
}

// 인터럽트가 꺼진 채로도 돈다 (시간은 루프로 어림한다)
void rtosFatalBlink(uint32_t time_ms)
{
  RCC->AHB2ENR |= RCC_AHB2ENR_GPIOBEN;
  GPIOB->MODER = (GPIOB->MODER & ~(3UL << (12 * 2))) | (1UL << (12 * 2));

  for (uint32_t t = 0; t < time_ms; t += 50)
  {
    GPIOB->ODR ^= (1UL << 12);
    for (volatile uint32_t i = 0; i < SystemCoreClock / 80; i++)
    {
    }
  }
}


/*
 * swtimer 를 쓰지 않을 때의 빈 함수. common/hw/src/swtimer.c 가 있으면 그것이 대신한다 (23)
 */
__attribute__((weak)) void swtimerISR(void)
{
}


#include "rtos.h"
#include "bsp.h"


// FreeRTOS 는 SysTick 을 시스템 틱으로 쓴다. HAL 도 같은 SysTick 을 쓴다
// (stm32c5xx_it.c 의 SysTick_Handler 가 HAL_IncTick() 과 xPortSysTickHandler() 를 함께 부른다).
// NUCLEO-C5A3ZG 와 같다.


static void fatalBlink(void);




void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
  (void)xTask;

  logPrintf("StackOverflow : %s\r\n", pcTaskName);
  rtosFatal("StackOverflow");
}

void vApplicationMallocFailedHook(void)
{
  logPrintf("MallocFailed\r\n");
  rtosFatal("MallocFailed");
}

/*
 * 되돌아오지 않는 오류. 콘솔이 없을 때도 보이도록 LED(PB12)를 아주 빠르게(약 10 Hz) 깜박인다.
 * 인터럽트를 끄고 레지스터를 바로 쓴다 — HAL · RTOS 상태를 믿지 않는다.
 * 24(폴트 기록)에서 msg 를 NO_INIT 에 남겨 다음 부팅에 찍게 한다.
 */
void rtosFatal(const char *msg)
{
  (void)msg;
  __disable_irq();
  fatalBlink();
}

static void fatalBlink(void)
{
  RCC->AHB2ENR |= RCC_AHB2ENR_GPIOBEN;
  GPIOB->MODER = (GPIOB->MODER & ~(3UL << (12 * 2))) | (1UL << (12 * 2));

  while (1)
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


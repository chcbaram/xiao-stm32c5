#include "beat.h"
#include "module.h"


/*
 * beat — RTOS 확인용 스레드 (26)
 *
 * 500 ms 마다 세마포어를 준다. apMain 이 beatWait() 로 받아 LED 를 뒤집는다.
 * 그래서 LED 1 초 주기가 나오면 스케줄러 · 두 스레드 · osDelayUntil · 세마포어가 모두 돈다.
 * 22 에서 USB · CLI 스레드가 생기면 지운다.
 */


static bool beatInit(void);
static void beatThread(void const *arg);

MODULE_DEF(beat)
{
  .name     = "beat",
  .priority = MODULE_PRI_NORMAL,
  .init     = beatInit,
};

static osSemaphoreId_t beat_sem;




static bool beatInit(void)
{
  beat_sem = osSemaphoreNew(1, 0, NULL);
  if (beat_sem == NULL)
  {
    return false;
  }
  return threadCreate("beat", beatThread, NULL, osPriorityAboveNormal, 512);
}

bool beatWait(uint32_t timeout_ms)
{
  return osSemaphoreAcquire(beat_sem, timeout_ms) == osOK;
}

static void beatThread(void const *arg)
{
  (void)arg;

  uint32_t next = osKernelGetTickCount();
  while (1)
  {
    next += 500;
    osDelayUntil(next);
    osSemaphoreRelease(beat_sem);
  }
}

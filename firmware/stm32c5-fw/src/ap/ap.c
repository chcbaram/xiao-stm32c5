#include "ap.h"


static void ledBlinkCount(uint32_t count, uint32_t on_ms, uint32_t off_ms);
static uint32_t clockCode(void);
static void beatThread(void const *arg);

static osSemaphoreId_t beat_sem;




void apInit(void)
{
  // 모듈은 여기서 threadCreate 로 스레드를 등록한다 (만드는 것은 apMain 의 threadBegin)
  beat_sem = osSemaphoreNew(1, 0, NULL);
  threadCreate("beat", beatThread, NULL, osPriorityAboveNormal, 512);
}

/*
 * USB 가 서기 전의 유일한 표시는 LED 다.
 *
 *   1. 빠르게 3 번 (100 ms)            → main 스레드까지 왔다 (20 · 26)
 *   2. 1 초 쉬고, 긴 점멸 N 번 (600 ms) → 클럭 상태 (21)
 *        1: HSE · LSE 정상 / 2: HSE 실패 / 3: LSE 실패 / 4: 둘 다
 *   3. 1 초 쉬고, 1 초 주기             → beat 스레드가 500 ms 마다 신호를 주고
 *                                         main 스레드가 받아서 뒤집는다 (26)
 *   치명 오류 (스택 넘침 · 메모리 부족 · configASSERT): 아주 빠르게(약 10 Hz) 계속
 */
void apMain(void)
{
  threadBegin();

  ledBlinkCount(3, 100, 100);

  // LSE 는 처음 켤 때 1~2 초 걸린다. 최대 3 초 기다린다
  uint32_t pre_time = millis();
  while (!bspLseIsReady() && millis() - pre_time < 3000)
  {
    delay(10);
  }
  delay(1000);

  ledBlinkCount(clockCode(), 600, 400);
  delay(1000);

  osSemaphoreAcquire(beat_sem, 0);   // 앞에서 쌓인 신호는 버린다
  while (1)
  {
    // beat 스레드가 신호를 주지 않으면 LED 는 멈춘다
    if (osSemaphoreAcquire(beat_sem, 2000) == osOK)
    {
      ledToggle(_DEF_LED1);
    }
    else
    {
      ledBlinkCount(5, 50, 50);   // 신호가 2 초 넘게 안 왔다
    }
  }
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

static uint32_t clockCode(void)
{
  const bsp_clock_t *clk = bspGetClock();
  bool hse_ok = clk->hse_ok;
  bool lse_ok = bspLseIsReady();

  if (hse_ok && lse_ok)  return 1;
  if (!hse_ok && lse_ok) return 2;
  if (hse_ok && !lse_ok) return 3;
  return 4;
}

static void ledBlinkCount(uint32_t count, uint32_t on_ms, uint32_t off_ms)
{
  for (uint32_t i = 0; i < count; i++)
  {
    ledOn(_DEF_LED1);
    delay(on_ms);
    ledOff(_DEF_LED1);
    delay(off_ms);
  }
}

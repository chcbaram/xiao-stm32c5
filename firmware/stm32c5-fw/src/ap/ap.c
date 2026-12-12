#include "ap.h"


static void ledBlinkCount(uint32_t count, uint32_t on_ms, uint32_t off_ms);
static uint32_t clockCode(void);




void apInit(void)
{
}

/*
 * USB 가 서기 전의 유일한 표시는 LED 다.
 *
 *   1. 빠르게 3 번 (100 ms)       → main 까지 왔고 클럭 · SysTick · GPIO 가 돈다 (20)
 *   2. 1 초 쉬고, 긴 점멸 N 번 (600 ms) → 클럭 상태 (21)
 *        1 번: HSE · LSE 모두 정상
 *        2 번: HSE 가 안 떴다 (USB 는 HSIDIV3 로 물러섰다)
 *        3 번: LSE 가 3 초 안에 준비되지 않았다
 *        4 번: 둘 다
 *   3. 1 초 쉬고, 1 초 주기 (500 ms 켜고 500 ms 끔) → 정상 동작
 */
void apMain(void)
{
  ledBlinkCount(3, 100, 100);

  // LSE 는 처음 켤 때 1~2 초 걸린다. 최대 3 초 기다린다
  uint32_t pre_time = millis();
  while (!bspLseIsReady() && millis() - pre_time < 3000)
  {
  }
  delay(1000);

  ledBlinkCount(clockCode(), 600, 400);
  delay(1000);

  while (1)
  {
    ledToggle(_DEF_LED1);
    delay(500);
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

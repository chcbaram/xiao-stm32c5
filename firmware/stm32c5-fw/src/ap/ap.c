#include "ap.h"


static void ledBlinkCount(uint32_t count, uint32_t on_ms, uint32_t off_ms);




void apInit(void)
{
}

/*
 * 로드맵 20: USB 가 서기 전의 유일한 표시는 LED 다.
 *
 *   시작: 빠르게 3 번 (100 ms)  → main 까지 왔고 클럭 · SysTick · GPIO 가 돈다
 *   그다음: 1 초 주기 (500 ms 켜고 500 ms 끔) → 정상
 *
 * 빠른 3 번이 안 보이고 LED 가 계속 꺼져 있으면 main 전에 멈춘 것이다.
 */
void apMain(void)
{
  ledBlinkCount(3, 100, 100);
  delay(500);

  while (1)
  {
    ledToggle(_DEF_LED1);
    delay(500);
  }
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

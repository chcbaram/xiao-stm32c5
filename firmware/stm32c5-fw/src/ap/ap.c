#include "ap.h"


static void ledBlinkCount(uint32_t count, uint32_t on_ms, uint32_t off_ms);
static uint32_t clockCode(void);




void apInit(void)
{
  // 각 모듈의 init() 이 우선순위 순서로 돈다 (MODULE_DEF 로 자기 등록).
  // 스레드가 필요한 모듈은 init 에서 threadCreate 로 등록하고, 여기서 한꺼번에 만든다.
  moduleInit();
  threadBegin();
}

/*
 * LED 표시 (USB 가 서지 않을 때의 유일한 표시)
 *
 *   1. 빠르게 3 번 (100 ms)            → main 스레드까지 왔다 (20 · 26)
 *   2. 1 초 쉬고, 긴 점멸 N 번 (600 ms) → 클럭 상태 (21)
 *        1: HSE · LSE 정상 / 2: HSE 실패 / 3: LSE 실패 / 4: 둘 다
 *   3. 1 초 주기                       → main 스레드가 돈다 (moduleUpdate 사이사이)
 *   치명 오류 (스택 넘침 · 메모리 부족 · configASSERT): 아주 빠르게(약 10 Hz) 계속
 *
 * 22 부터는 CLI(CDC 0)와 로그(CDC 1)가 주된 눈이다. beat 모듈(26 의 임시 시험)은 지웠다.
 */
void apMain(void)
{
  uint32_t pre_time;


  ledBlinkCount(3, 100, 100);

  // LSE 는 처음 켤 때 1~2 초 걸린다. 최대 3 초 기다린다
  pre_time = millis();
  while (!bspLseIsReady() && millis() - pre_time < 3000)
  {
    moduleUpdate();
    delay(10);
  }
  logPrintf("[%s] LSE %s\n", bspLseIsReady() ? "OK" : "E_", bspLseIsReady() ? "ready" : "not ready");
  delay(1000);
  ledBlinkCount(clockCode(), 600, 400);
  delay(1000);

  pre_time = millis();
  while (1)
  {
    if (millis() - pre_time >= 500)
    {
      pre_time = millis();
      ledToggle(_DEF_LED1);
    }
    moduleUpdate();
    delay(2);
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

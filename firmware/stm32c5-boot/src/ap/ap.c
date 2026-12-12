#include "ap.h"


/*
 * 부트로더 메인 루프 (41 · 42)
 *
 *   apInit → moduleInit: boot 모듈(우선순위 HIGH)이 먼저 앱을 검사해서 맞으면 점프한다 (42).
 *   여기까지 오면 머문 것이다. usb · log · cli 모듈이 USB CDC 두 채널을 열었다.
 *
 *   LED: 100 ms 마다 토글 (앱은 1 초 주기) — 부트로더에 머물러 있다는 표시 (사용자 요청, 42)
 *
 *   RTOS 가 없으므로 일은 모듈의 update 로 돈다 (ap/modules/common/usb · log · cli).
 */
void apInit(void)
{
  moduleInit();

  logBoot(false);
}

void apMain(void)
{
  uint32_t pre_time;


  pre_time = millis();
  while (1)
  {
    if (millis() - pre_time >= 100)
    {
      pre_time = millis();
      ledToggle(_DEF_LED1);
    }

    moduleUpdate();
  }
}

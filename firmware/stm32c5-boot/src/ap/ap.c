#include "ap.h"


/*
 * 부트로더 메인 루프 (41)
 *
 *   41: 항상 머문다. USB CDC 두 채널을 열고 CLI(CDC 0) · 로그(CDC 1)를 돌린다.
 *   42: 앱 TAG 를 검사해서 맞으면 점프한다 (40 5절).
 *
 *   LED: 200 ms 마다 토글 (앱은 1 초 주기) — 부트로더에 머물러 있다는 표시
 *
 *   RTOS 가 없으므로 일은 모듈의 update 로 돈다 (ap/modules/common/usb · log · cli).
 */
void apInit(void)
{
  moduleInit();
}

void apMain(void)
{
  uint32_t pre_time;


  logPrintf("[  ] boot : stay in bootloader (41: no app jump yet)\n");

  pre_time = millis();
  while (1)
  {
    if (millis() - pre_time >= 200)
    {
      pre_time = millis();
      ledToggle(_DEF_LED1);
    }

    moduleUpdate();
  }
}

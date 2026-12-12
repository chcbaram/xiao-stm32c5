#include "ap.h"
#include "boot/boot.h"


static void bootUp(void);


/*
 * 부트로더 메인 (41 · 42)
 *
 *   apInit → bootUp() : 앱으로 넘어갈지 머물지 여기서 정한다. 넘어가면 돌아오지 않는다.
 *            moduleInit() : 머물 때만 온다. usb · log · cli · cmd 모듈이 USB CDC 두 채널을 연다.
 *   bootUp() 은 USB 를 켜기 전에 돈다. 점프하면 PC 에는 부트로더가 한 번도 보이지 않는다 (40 6절).
 *
 *   LED: 100 ms 마다 토글 (앱은 1 초 주기) — 부트로더에 머물러 있다는 표시 (사용자 요청, 42)
 *
 *   RTOS 가 없으므로 일은 모듈의 update 로 돈다 (ap/modules/common/usb · log · cli).
 */
void apInit(void)
{
  bootUp();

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

/*
 * 부팅 판정 (42 · 46, 40 3절 · 6절). apm32e103-kit · FRDM 과 같은 자리 · 흐름이다. USB 를 켜기 전에 돈다.
 *
 *   1. 요청 확인   — 어떤 모드로 실행되었나
 *                    MODE_BIT_BOOT : 앱이 부트로더를 요청 (reset boot · cmd FW_UPDATE) → 앱을 실행하지 않는다
 *                    update ready  : 외부 플래시 상태 기록 READY · COPYING (46 주 경로, 앱이 받아 두고 리셋)
 *   2. 업데이트    — 새 이미지를 앱 영역으로 옮긴다. 실패해도 3 으로 간다 (옛 앱이 남아 있을 수 있다)
 *   3. 앱 실행     — bootJumpFirm() 이 앱 검사(TAG · CRC · firm_ver_t) 후 점프한다. 돌아오면 앱이 없다
 *   4. 머문다      — 앱이 뜨지 않으므로 리셋 원인을 여기서 기록한다 (resetCommit)
 *
 * 점프에 실패하면 업데이트 이미지를 다시 옮기는 단계(apm32e103-kit)는 47 에서 상태 기록 규칙과 같이 정한다.
 */
void bootUp(void)
{
  bool        is_run_fw    = true;
  bool        is_update_fw = false;
  uint16_t    err_code;
  const char *stay_reason;


  //-- 1. 요청 확인
  //
  if (resetGetBootMode() & (1 << MODE_BIT_BOOT))
  {
    logPrintf("[  ] boot : MODE_BIT_BOOT\n");
    is_run_fw = false;
  }
  if (bootIsUpdate() == true)
  {
    logPrintf("[  ] boot : update ready\n");
    is_update_fw = true;
  }

  //-- 2. 업데이트 (외부 플래시 → 앱 영역)
  //
  if (is_update_fw == true)
  {
    err_code = bootUpdateFirm();
    if (err_code != OK)
      logPrintf("[E_] boot : update err 0x%04X\n", err_code);
  }

  //-- 3. 앱 실행 (앱 검사는 bootJumpFirm 안에서 한 번)
  //
  if (is_run_fw == true)
  {
    err_code    = bootJumpFirm();         // 성공하면 돌아오지 않는다
    stay_reason = "no valid app";
    logPrintf("[E_] boot : jump err 0x%04X\n", err_code);
  }
  else
  {
    stay_reason = "boot request";
  }

  //-- 4. 머문다
  //
  //   리셋 원인(TAMP 백업 레지스터)은 점프하면 앱의 resetInit() 이 읽고 지운다. 머물면 앱이 뜨지 않으므로
  //   여기서 대신 기록한다 — 지우지 않으면 MODE_BIT_BOOT 가 남아 다음 리셋에도 머문다.
  //
  logPrintf("[  ] boot : stay (%s)\n", stay_reason);
  resetCommit();                          // 원인 · 모드 지움, 횟수 + 1
}

#include "ap.h"
#include "boot/boot.h"


static void bootUp(void);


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

void bootUp(void)
{
  bool        is_run_fw    = true;
  bool        is_update_fw = false;
  uint16_t    err_code;
  const char *stay_reason = "boot request";


  if (resetGetBootMode() & (1 << MODE_BIT_BOOT))
  {
    logPrintf("[  ] boot : MODE_BIT_BOOT\n");
    is_run_fw = false;
  }
  if (resetGetBootMode() & (1 << MODE_BIT_UPDATE))
  {
    logPrintf("[  ] boot : MODE_BIT_UPDATE\n");
    is_update_fw = true;
  }

  if (is_update_fw == true)
  {
    err_code = bootUpdateFirm();
    if (err_code != OK)
      logPrintf("[E_] boot : update err 0x%04X\n", err_code);
  }

  if (is_run_fw == true && bootIsFirmConfirmed() != true)
  {
    uint32_t try_cnt = resetGetBootTry() + 1;

    resetSetBootTry(try_cnt);
    logPrintf("[  ] boot : not confirmed, try %d/%d\n", (int)try_cnt, HW_BOOT_TRY_MAX);
    if (try_cnt > HW_BOOT_TRY_MAX)
    {
      err_code = bootRollbackFirm();
      if (err_code != OK)
      {
        logPrintf("[E_] boot : rollback err 0x%04X\n", err_code);
        is_run_fw   = false;
        stay_reason = "no rollback";
      }
    }
  }

  // 확인된 앱이 폴트를 되풀이하면 되돌리지 않고 머문다 (40 8절 5)
  if (is_run_fw == true && resetGetFaultCount() >= HW_BOOT_FAULT_MAX)
  {
    is_run_fw   = false;
    stay_reason = "fault loop";
  }

  if (is_run_fw == true)
  {
    err_code = bootJumpFirm();         // 돌아오면 실패
    logPrintf("[E_] boot : jump err 0x%04X\n", err_code);

    err_code = bootRestoreFirm();
    if (err_code == OK)
      err_code = bootJumpFirm();
    logPrintf("[E_] boot : restore err 0x%04X\n", err_code);
    stay_reason = "no valid app";
  }

  // 머문 동안 사람이 고칠 수 있으므로 시도 · 폴트 횟수를 지운다. 다음 부팅은 처음부터 센다
  resetConfirmBoot();

  // 앱이 뜨지 않으므로 앱의 resetInit() 대신 리셋 원인을 기록한다. 안 지우면 MODE_BIT_BOOT 가 남아 계속 머문다
  logPrintf("[  ] boot : stay (%s)\n", stay_reason);
  resetCommit();
}

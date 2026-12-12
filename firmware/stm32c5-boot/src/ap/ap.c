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
  const char *stay_reason;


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
  else
  {
    stay_reason = "boot request";
  }

  // 앱이 뜨지 않으므로 앱의 resetInit() 대신 리셋 원인을 기록한다. 안 지우면 MODE_BIT_BOOT 가 남아 계속 머문다
  logPrintf("[  ] boot : stay (%s)\n", stay_reason);
  resetCommit();
}

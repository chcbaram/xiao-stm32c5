#include "module.h"


#ifdef _USE_HW_CLI


/*
 * cli — CDC 0 의 CLI (부트로더, 41)
 *
 * 앱은 스레드로 돌리지만 부트로더는 RTOS 가 없어 update 로 돈다.
 * 포트가 새로 열리면(DTR) 프롬프트를 다시 찍어 준다.
 */


static bool cliModuleInit(void);
static void cliModuleUpdate(void const *arg);

MODULE_DEF(cli)
{
  .name     = "cli",
  .priority = MODULE_PRI_NORMAL,
  .init     = cliModuleInit,
  .update   = cliModuleUpdate,
};


static uint32_t open_cnt   = 0;
static uint32_t open_time  = 0;
static bool     open_wait  = false;




static bool cliModuleInit(void)
{
  open_cnt = cdcGetOpenCount(HW_CDC_CH_CLI);
  return cliOpen(HW_UART_CH_CLI, 115200);
}

static void cliModuleUpdate(void const *arg)
{
  (void)arg;

  // 포트가 새로 열렸으면 50 ms 뒤 프롬프트를 보여 준다 (열기 전에 찍은 것은 버려졌다)
  if (cdcGetOpenCount(HW_CDC_CH_CLI) != open_cnt)
  {
    open_cnt  = cdcGetOpenCount(HW_CDC_CH_CLI);
    open_time = millis();
    open_wait = true;
  }
  if (open_wait && millis() - open_time >= 50)
  {
    open_wait = false;
    cliBegin();
  }

  cliMain();
}

#endif

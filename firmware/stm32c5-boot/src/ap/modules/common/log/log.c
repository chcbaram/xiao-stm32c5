#include "module.h"


#ifdef _USE_HW_LOG


/*
 * log — 쌓인 로그를 CDC 1 로 보낸다 (부트로더, 41)
 *
 * 앱은 log 스레드로 돌리지만 부트로더는 RTOS 가 없어 update 로 돈다.
 * init 에서 logOpen() — usb 모듈(cdcInit) 뒤라야 CDC 1 에 열린다 (42).
 *
 * CDC 1 이 새로 열리면 50 ms 뒤부터 보낸다. pyserial 은 open() 에서 DTR 을 올린 다음
 * 받기 버퍼를 비운다(reset_input_buffer). 열리자마자 보내면 쌓여 있던 부팅 로그가 PC 에서
 * 버려진다 (41 에서 잼: pkt.sent 는 늘었는데 cdc_log.py 에 아무것도 안 나왔다).
 */


static bool logModuleInit(void);
static void logModuleUpdate(void const *arg);

MODULE_DEF(log)
{
  .name     = "log",
  .priority = MODULE_PRI_2,
  .init     = logModuleInit,
  .update   = logModuleUpdate,
};


static uint32_t open_cnt  = 0;
static uint32_t open_time = 0;
static bool     open_wait = false;




static bool logModuleInit(void)
{
  open_cnt = cdcGetOpenCount(HW_CDC_CH_DATA);
  return logOpen(HW_LOG_CH, 115200);
}

static void logModuleUpdate(void const *arg)
{
  (void)arg;

  if (cdcGetOpenCount(HW_CDC_CH_DATA) != open_cnt)
  {
    open_cnt  = cdcGetOpenCount(HW_CDC_CH_DATA);
    open_time = millis();
    open_wait = true;
  }
  if (open_wait)
  {
    if (millis() - open_time < 50) return;
    open_wait = false;
  }

  logUpdate();
}

#endif

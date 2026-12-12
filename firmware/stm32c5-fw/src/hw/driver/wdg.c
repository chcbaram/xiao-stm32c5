#include "wdg.h"


#ifdef _USE_HW_WDG
#include "cli.h"
#include "reset.h"
#include "log.h"
#include "stm32c5xx_ll_iwdg.h"


/*
 * 워치독 (47) — IWDG. stm32c0316-dk wdg.c 와 같은 API (wdgInit · wdgBegin · wdgRefresh)
 *
 *   LSI 32 kHz / 32 = 1 kHz → 리로드 값이 곧 ms (최대 4095).
 *   소프트웨어로 켠 IWDG 는 시스템 리셋에 꺼진다 (HAL iwdg 설명). 그래서 리셋 뒤 TinyUF2 · 부트로더는
 *   워치독 없이 돈다. 옵션 바이트 IWDG_SW 가 0(하드웨어 시작)이면 다르다 — `wdg info` 로 읽어 본다.
 *
 *   TinyUF2 가 RSR 을 지워 다음 부팅에 워치독 리셋인지 알 수 없다. 그래서 만료 WDG_EWI_MS 전
 *   조기 경고 인터럽트(EWI)에서 원인 WDG 를 남기고 폴트 횟수를 올린다 — 확인된 앱이 멈춤을
 *   되풀이해도 부트로더가 머문다 (47, 폴트 반복과 같다).
 */
#define WDG_EWI_MS   50U
#define WDG_READY_MS 100U


#if CLI_USE(HW_WDG)
static void cliCmd(cli_args_t *args);
#endif

static bool     is_begin = false;
static bool     is_stop  = false; // CLI 시험: 갱신을 멈춘다
static uint32_t wdg_time = 0;




bool wdgInit(void)
{
#if CLI_USE(HW_WDG)
  cliAdd("wdg", cliCmd);
#endif
  return true;
}

bool wdgBegin(uint32_t time_ms)
{
  uint32_t pre_time;


  if (time_ms <= WDG_EWI_MS || time_ms > 4095)
    return false;

  LL_IWDG_Enable(IWDG);
  LL_IWDG_EnableWriteAccess(IWDG);
  LL_IWDG_SetPrescaler(IWDG, LL_IWDG_PRESCALER_32);
  LL_IWDG_SetReloadCounter(IWDG, time_ms);
  IWDG->EWCR = IWDG_EWCR_EWIE | WDG_EWI_MS;

  pre_time = millis();
  while (LL_IWDG_IsReady(IWDG) != 1)
  {
    if (millis() - pre_time >= WDG_READY_MS)
    {
      logPrintf("[E_] wdgBegin()\n");
      return false;
    }
  }
  LL_IWDG_ReloadCounter(IWDG);

  HAL_CORTEX_NVIC_SetPriority(IWDG_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_0, HAL_CORTEX_NVIC_SUB_PRIORITY_0);
  HAL_CORTEX_NVIC_EnableIRQ(IWDG_IRQn);

  wdg_time = time_ms;
  is_begin = true;
  logPrintf("[OK] wdgBegin()\n");
  logPrintf("     timeout   : %d ms\n", (int)time_ms);
  return true;
}

bool wdgRefresh(void)
{
  if (is_begin != true || is_stop == true)
    return false;

  LL_IWDG_ReloadCounter(IWDG);
  return true;
}

bool wdgIsBegin(void)
{
  return is_begin;
}

void IWDG_IRQHandler(void)
{
  if (LL_IWDG_IsActiveFlag_EWIF(IWDG))
  {
    LL_IWDG_ClearFlag_EWIF(IWDG);
    resetMarkReason(RESET_BIT_WDG);
    resetIncFaultCount();
  }
}


#if CLI_USE(HW_WDG)
void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    uint32_t optsr = FLASH->OPTSR_CUR;

    cliPrintf("begin     : %s\n", is_begin ? "on" : "off");
    cliPrintf("timeout   : %d ms (EWI %d ms before)\n", (int)wdg_time, (int)WDG_EWI_MS);
    cliPrintf("refresh   : %s\n", is_stop ? "stopped (test)" : "apMain loop");
    cliPrintf("IWDG_SW   : %d (%s)\n", (optsr & FLASH_OPTSR_CUR_IWDG_SW) ? 1 : 0,
              (optsr & FLASH_OPTSR_CUR_IWDG_SW) ? "software start" : "hardware start");
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "test") && args->isStr(1, "stop"))
  {
    cliPrintf("refresh stopped, reset in %d ms\n", (int)wdg_time);
    is_stop = true;
    ret     = true;
  }

  if (ret == false)
  {
    cliPrintf("wdg info\n");
    cliPrintf("wdg test stop\n");
  }
}
#endif

#endif

#include "reset.h"
#include "cli.h"


#ifdef _USE_HW_RESET
#include "rtc.h"
#include "stm32c5xx_ll_tamp.h"


/*
 * 리셋 원인과 부트 모드 (24) — NUCLEO reset.c 를 이 보드에 맞게 고쳤다.
 *
 * 이 보드는 리셋할 때마다 TinyUF2 가 먼저 돌고, TinyUF2 가 RCC RSR(리셋 원인 플래그)을
 * 지우고 넘긴다 (22 의 handoff 에서 RSR = 0). 그래서 RSR 대신 TAMP 백업 레지스터
 * (백업 도메인, 리셋을 넘는다)로 판단한다.
 *
 *   magic 없음                  → POWER  백업 도메인이 새로 켜졌다 = 전원 인가
 *   남겨 둔 원인 있음            → 그 원인 (SOFT · FAULT) — 우리가 리셋하기 전에 적는다
 *   둘 다 아님                   → PIN    리셋 버튼 등 외부 리셋 (워치독과는 구별 못 함)
 *   handoff 의 RSR 이 0 이 아님  → RSR 대로 더한다 (TinyUF2 가 남겨 줄 때만)
 *
 * 백업 레지스터는 28~31 번을 쓴다 (hw_def.h). TinyUF2 가 낮은 번호를 쓸 수도 있어서다.
 * 부팅 때 32 개 전체를 스냅샷으로 남긴다 (CLI `reset bkp`).
 *
 * 부트로더 (42): resetInit() 은 **읽기만 한다.** 앱으로 점프하면 원인 · 횟수 · 모드를 앱의
 * resetInit() 이 그대로 읽어 기록한다 (부트로더가 지우면 앱은 원인을 못 본다).
 * 부트로더에 머물 때만 resetCommit() 으로 앱의 resetInit() 과 같이 기록한다(원인 · 모드 지움, 횟수 + 1).
 */

#define RESET_BKP_MAGIC_VALUE   0x58433531U     // "XC51"

// TinyUF2 더블탭 표시 (44). RAM 맨 끝 4 B 에 이 값이 있으면 TinyUF2 가 UF2 드라이브로 머문다.
// tinyuf2 src/main.c 의 DBL_TAP_MAGIC. 24 에서 TinyUF2 가 이 자리만 쓰는 것을 확인했다 (02 4절)
#define RESET_UF2_DBL_TAP_ADDR  0x2003FFFCU
#define RESET_UF2_DBL_TAP_MAGIC 0xF01669EFU


#if CLI_USE(HW_RESET)
static void cliCmd(cli_args_t *args);
#endif

static bool     is_init     = false;
static uint32_t reset_bits  = 0;
static uint32_t boot_mode   = 0;
static uint32_t reset_count = 0;
static bool     is_commit   = false; // resetCommit() 으로 원인을 기록했다 (= 부트로더에 머문다)
static uint32_t bkp_snap[LL_TAMP_BKP_NUMBER];

static const char *reset_bit_str[RESET_BIT_MAX] =
  {
    "RESET_BIT_POWER",
    "RESET_BIT_PIN",
    "RESET_BIT_WDG",
    "RESET_BIT_SOFT",
    "RESET_BIT_ETC",
    "RESET_BIT_FAULT",
    "RESET_BIT_JUMP",
  };

static const char *mode_bit_str[MODE_BIT_MAX] =
  {
    "MODE_BIT_BOOT",
    "MODE_BIT_UPDATE",
  };




bool resetInit(void)
{
  uint32_t rsr = handoff.rcc_rsr;
  uint32_t reason;
  uint32_t magic = 0;


  for (uint32_t i = 0; i < LL_TAMP_BKP_NUMBER; i++)
  {
    rtcGetReg(i, &bkp_snap[i]);
  }

  rtcGetReg(HW_RTC_RESET_MAGIC, &magic);
  if (magic != RESET_BKP_MAGIC_VALUE)
  {
    reset_bits |= (1 << RESET_BIT_POWER);
    reset_count = 0;
    boot_mode   = 0;
  }
  else
  {
    rtcGetReg(HW_RTC_RESET_BITS, &reason);
    rtcGetReg(HW_RTC_BOOT_MODE, &boot_mode);
    rtcGetReg(HW_RTC_RESET_CNT, &reset_count);
    reset_count++;

    if (reason != 0)
      reset_bits |= reason;
    else
      reset_bits |= (1 << RESET_BIT_PIN);
  }

  if (rsr & RCC_RSR_PINRSTF)                     reset_bits |= (1 << RESET_BIT_PIN);
  if (rsr & RCC_RSR_BORRSTF)                     reset_bits |= (1 << RESET_BIT_POWER);
  if (rsr & (RCC_RSR_IWDGRSTF | RCC_RSR_WWDGRSTF)) reset_bits |= (1 << RESET_BIT_WDG);
  if (rsr & RCC_RSR_SFTRSTF)                     reset_bits |= (1 << RESET_BIT_SOFT);
  if (rsr & RCC_RSR_LPWRRSTF)                    reset_bits |= (1 << RESET_BIT_ETC);

  is_init = true;

  logPrintf("[OK] resetInit()\n");
  logPrintf("     count     : %d\n", (int)reset_count);
  for (int i = 0; i < RESET_BIT_MAX; i++)
  {
    if (reset_bits & (1 << i))
      logPrintf("     %s\n", reset_bit_str[i]);
  }
  for (int i = 0; i < MODE_BIT_MAX; i++)
  {
    if (boot_mode & (1 << i))
      logPrintf("     %s\n", mode_bit_str[i]);
  }

#if CLI_USE(HW_RESET)
  cliAdd("reset", cliCmd);
#endif
  return true;
}

void resetCommit(void)
{
  // 부트로더에 머물 때만 (42). 앱의 resetInit() 이 하는 기록과 같다

  rtcSetReg(HW_RTC_RESET_MAGIC, RESET_BKP_MAGIC_VALUE);
  rtcSetReg(HW_RTC_RESET_BITS, 0);
  rtcSetReg(HW_RTC_BOOT_MODE, 0);
  rtcSetReg(HW_RTC_RESET_CNT, reset_count);
  is_commit = true;
}

bool resetIsCommit(void)
{
  return is_commit;
}

void resetLog(void)
{
}

void resetMarkReason(uint32_t reset_bit)
{
  uint32_t reason = 0;

  rtcGetReg(HW_RTC_RESET_BITS, &reason);
  rtcSetReg(HW_RTC_RESET_BITS, reason | (1UL << reset_bit));
}

void resetToResetBy(uint32_t reset_bit)
{
  resetMarkReason(reset_bit);
  HAL_CORTEX_NVIC_SystemReset();
}

void resetToReset(void)
{
  resetToResetBy(RESET_BIT_SOFT);
}

void resetToUf2(void)
{
  *(volatile uint32_t *)RESET_UF2_DBL_TAP_ADDR = RESET_UF2_DBL_TAP_MAGIC;
  __DSB();
  resetToReset();
}

void resetToBoot(void)
{
  resetSetBootMode(1 << MODE_BIT_BOOT);
  resetToReset();
}

void resetToUpdate(void)
{
  resetSetBootMode(1 << MODE_BIT_UPDATE);
  resetToReset();
}

uint32_t resetGetBits(void)
{
  return reset_bits;
}

void resetSetBits(uint32_t data)
{
  reset_bits = data;
}

void resetSetBootMode(uint32_t data)
{
  boot_mode = data;
  rtcSetReg(HW_RTC_BOOT_MODE, data);
}

uint32_t resetGetBootMode(void)
{
  return boot_mode;
}

uint32_t resetGetCount(void)
{
  return reset_count;
}

uint32_t resetGetBootTry(void)
{
  uint32_t count = 0;

  rtcGetReg(HW_RTC_BOOT_TRY, &count);
  return count;
}

void resetSetBootTry(uint32_t count)
{
  rtcSetReg(HW_RTC_BOOT_TRY, count);
}

uint32_t resetGetFaultCount(void)
{
  uint32_t count = 0;

  rtcGetReg(HW_RTC_FAULT_CNT, &count);
  return count;
}

void resetIncFaultCount(void)
{
  rtcSetReg(HW_RTC_FAULT_CNT, resetGetFaultCount() + 1);
}

void resetConfirmBoot(void)
{
  rtcSetReg(HW_RTC_BOOT_TRY, 0);
  rtcSetReg(HW_RTC_FAULT_CNT, 0);
}


#if CLI_USE(HW_RESET)
void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    cliPrintf("count     : %d (boots since power-on)\n", (int)reset_count);
    cliPrintf("RSR       : 0x%08X (at handoff, TinyUF2 clears it)\n", (int)handoff.rcc_rsr);
    cliPrintf("reset bits:\n");
    for (int i = 0; i < RESET_BIT_MAX; i++)
    {
      if (reset_bits & (1 << i))
        cliPrintf("  %s\n", reset_bit_str[i]);
    }
    cliPrintf("boot mode : 0x%X\n", (int)boot_mode);
    cliPrintf("boot try  : %d / %d\n", (int)resetGetBootTry(), HW_BOOT_TRY_MAX);
    cliPrintf("fault cnt : %d / %d\n", (int)resetGetFaultCount(), HW_BOOT_FAULT_MAX);
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "bkp"))
  {
    cliPrintf("TAMP BKPxR  (snapshot at boot / now)\n");
    for (uint32_t i = 0; i < LL_TAMP_BKP_NUMBER; i++)
    {
      uint32_t now = 0;

      rtcGetReg(i, &now);

      if (bkp_snap[i] != 0 || now != 0)
        cliPrintf("  %2d : 0x%08X / 0x%08X\n", (int)i, (int)bkp_snap[i], (int)now);
    }
    cliPrintf("  (others are 0)\n");
    ret = true;
  }

  if (args->argc == 0 || (args->argc == 1 && args->isStr(0, "reset")))
  {
    if (args->argc == 0)
    {
      // 인자 없는 `reset` 은 도움말 (실수로 리셋하지 않게)
    }
    else
    {
      cliPrintf("reset...\n");
      delay(100);
      resetToReset();
    }
  }

  if (args->argc == 1 && args->isStr(0, "uf2"))
  {
    cliPrintf("reset (TinyUF2 drive)...\n");
    delay(100);
    resetToUf2();
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "boot"))
  {
    cliPrintf("reset (boot mode)...\n");
    delay(100);
    resetToBoot();
    ret = true;
  }

  if (ret == false)
  {
    cliPrintf("reset info\n");
    cliPrintf("reset bkp\n");
    cliPrintf("reset reset\n");
    cliPrintf("reset boot\n");
    cliPrintf("reset uf2\n");
  }
}
#endif

#endif

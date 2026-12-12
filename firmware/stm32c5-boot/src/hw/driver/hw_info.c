#include "hw_info.h"


#ifdef _USE_HW_INFO
#include "cli.h"
#include "swtimer.h"


/*
 * hw_info — 디버거 대신 쓰는 확인 명령 (22)
 *
 *   hwinfo                도움말 (하위 명령 목록)
 *   hwinfo info           보드 · 펌웨어 · 클럭 · UID · 리셋 원인
 *   hwinfo handoff        TinyUF2 가 넘겨줄 때의 상태 (20 에서 기록)
 *   hwinfo clock          클럭 상태 (21)
 *   hwinfo ram fill       남는 RAM 에 무늬를 채운다 → 리셋 → hwinfo ram check
 *   hwinfo ram check      바뀐 범위를 찍는다 = TinyUF2 가 쓰는 RAM (02 4절)
 *   hwinfo swtimer        1 ms swtimer 가 millis 와 같은 빠르기로 도는지, 주기 콜백 횟수 (23)
 *
 * 명령은 hwinfo 하나에 하위 명령으로 둔다 (FRDM 과 같다. 처음에는 최상위 명령 다섯 개였다).
 *
 * 최근 프로젝트(NUCLEO · FRDM)처럼 모듈이 아니라 hw 드라이버에 둔다. reset 명령은 24(reset.c).
 */


#if CLI_USE(HW_INFO)
static void cliCmd(cli_args_t *args);
static void hwInfoShowBoard(void);
static void hwInfoShowHandoff(void);
static void hwInfoShowClock(void);
static void hwInfoRamFill(void);
static void hwInfoRamCheck(void);
#ifdef _USE_HW_SWTIMER
static void hwInfoSwtimerTest(void);
#endif
#endif


extern uint32_t _enoinit;
extern uint32_t __StackLimit;
extern uint32_t _fw_flash_begin;
extern volatile const firm_ver_t firm_ver;


extern uint32_t _noinit_end;
extern uint32_t _estack;

#define RAM_TEST_MAGIC      0x52414D54U     // "RAMT"
#define RAM_STACK_KEEP      (1 * 1024)      // MSP(인터럽트 스택) 자리. 스레드는 PSP 라 ISR 만 쓴다
#define RAM_END             0x20040000U
#define RAM_RANGE_CNT       3

typedef struct
{
  uint32_t magic;
  uint32_t r_begin[RAM_RANGE_CNT];
  uint32_t r_end[RAM_RANGE_CNT];
} ram_test_t;

static volatile ram_test_t ram_test __attribute__((section(".noinit")));




bool hwInfoInit(void)
{
#if CLI_USE(HW_INFO)
  cliAdd("hwinfo", cliCmd);
#endif
  return true;
}




#if CLI_USE(HW_INFO)
static const char *hwInfoRsrStr(uint32_t rsr, char *buf, int len)
{
  buf[0] = 0;
  if (rsr & RCC_RSR_LPWRRSTF) strncat(buf, "LPWR ", len - strlen(buf) - 1);
  if (rsr & RCC_RSR_WWDGRSTF) strncat(buf, "WWDG ", len - strlen(buf) - 1);
  if (rsr & RCC_RSR_IWDGRSTF) strncat(buf, "IWDG ", len - strlen(buf) - 1);
  if (rsr & RCC_RSR_SFTRSTF)  strncat(buf, "SOFT ", len - strlen(buf) - 1);
  if (rsr & RCC_RSR_BORRSTF)  strncat(buf, "POR/BOR ", len - strlen(buf) - 1);
  if (rsr & RCC_RSR_PINRSTF)  strncat(buf, "PIN ", len - strlen(buf) - 1);
  if (buf[0] == 0) strncat(buf, "-", len - 1);
  return buf;
}

static const char *hwInfoSwsStr(uint32_t cfgr1)
{
  switch ((cfgr1 & RCC_CFGR1_SWS) >> RCC_CFGR1_SWS_Pos)
  {
    case 0:  return "HSIDIV3";
    case 1:  return "HSIS";
    case 2:  return "HSE";
    default: return "PSIS";
  }
}

void hwInfoShowBoard(void)
{
  uint32_t uid[3];
  char     rsr_buf[48];

  uid[0] = ((volatile uint32_t *)UID_BASE)[0];
  uid[1] = ((volatile uint32_t *)UID_BASE)[1];
  uid[2] = ((volatile uint32_t *)UID_BASE)[2];

  cliPrintf("Board     : %s\n", firm_ver.name_str);
  cliPrintf("Version   : %s\n", firm_ver.version_str);
  cliPrintf("Build     : %s %s\n", __DATE__, __TIME__);
  cliPrintf("Addr      : 0x%08X\n", (int)firm_ver.firm_addr);
  cliPrintf("MCU       : STM32C5A3 (DBGMCU IDCODE 0x%08X)\n", (int)DBGMCU->IDCODE);
  cliPrintf("Flash     : %d KB\n", (int)(*(volatile uint16_t *)FLASHSIZE_BASE));
  cliPrintf("UID       : %08X %08X %08X\n", (int)uid[2], (int)uid[1], (int)uid[0]);
  cliPrintf("SYSCLK    : %d MHz (%s)\n", (int)(HAL_RCC_GetSYSCLKFreq() / 1000000), hwInfoSwsStr(RCC->CFGR1));
  cliPrintf("Reset     : %s (RSR 0x%08X, at handoff)\n", hwInfoRsrStr(handoff.rcc_rsr, rsr_buf, sizeof(rsr_buf)), (int)handoff.rcc_rsr);
  cliPrintf("BootCount : %d (handoff NO_INIT)\n", (int)handoff.boot_count);
  cliPrintf("Uptime    : %d ms\n", (int)millis());
#ifdef _USE_HW_RTOS
  cliPrintf("Heap      : %d / %d bytes free\n", (int)xPortGetFreeHeapSize(), configTOTAL_HEAP_SIZE);
#endif
}

void hwInfoShowHandoff(void)
{
  char rsr_buf[48];

  cliPrintf("magic        : 0x%08X %s\n", (int)handoff.magic, handoff.magic == HANDOFF_MAGIC ? "OK" : "NG");
  cliPrintf("boot_count   : %d\n", (int)handoff.boot_count);
  cliPrintf("VTOR         : 0x%08X\n", (int)handoff.vtor);
  cliPrintf("MSP          : 0x%08X\n", (int)handoff.msp);
  cliPrintf("CONTROL      : 0x%08X\n", (int)handoff.control);
  cliPrintf("PRIMASK      : %d\n", (int)handoff.primask);
  cliPrintf("BASEPRI      : 0x%02X\n", (int)handoff.basepri);
  cliPrintf("SysTick CTRL : 0x%08X  LOAD %d\n", (int)handoff.systick_ctrl, (int)handoff.systick_load);
  cliPrintf("ICSR         : 0x%08X\n", (int)handoff.icsr);
  cliPrintf("NVIC enabled :");
  for (int i = 0; i < 4 * 32; i++)
  {
    if (handoff.nvic_iser[i / 32] & (1UL << (i % 32))) cliPrintf(" %d", i);
  }
  cliPrintf("\n");
  cliPrintf("NVIC pending :");
  for (int i = 0; i < 4 * 32; i++)
  {
    if (handoff.nvic_ispr[i / 32] & (1UL << (i % 32))) cliPrintf(" %d", i);
  }
  cliPrintf("\n");
  cliPrintf("RCC CR1      : 0x%08X  (HSIS %d HSIDIV3 %d PSIS %d HSE %d HSERDY %d)\n", (int)handoff.rcc_cr1,
            (handoff.rcc_cr1 & RCC_CR1_HSISON) != 0, (handoff.rcc_cr1 & RCC_CR1_HSIDIV3ON) != 0,
            (handoff.rcc_cr1 & RCC_CR1_PSISON) != 0, (handoff.rcc_cr1 & RCC_CR1_HSEON) != 0,
            (handoff.rcc_cr1 & RCC_CR1_HSERDY) != 0);
  cliPrintf("RCC CR2      : 0x%08X\n", (int)handoff.rcc_cr2);
  cliPrintf("RCC CFGR1    : 0x%08X  (SYSCLK %s)\n", (int)handoff.rcc_cfgr1, hwInfoSwsStr(handoff.rcc_cfgr1));
  cliPrintf("RCC CFGR2    : 0x%08X\n", (int)handoff.rcc_cfgr2);
  cliPrintf("RCC AHB1ENR  : 0x%08X\n", (int)handoff.rcc_ahb1enr);
  cliPrintf("RCC AHB2ENR  : 0x%08X\n", (int)handoff.rcc_ahb2enr);
  cliPrintf("RCC APB1LENR : 0x%08X\n", (int)handoff.rcc_apb1lenr);
  cliPrintf("RCC APB1HENR : 0x%08X\n", (int)handoff.rcc_apb1henr);
  cliPrintf("RCC APB2ENR  : 0x%08X  (USB %d)\n", (int)handoff.rcc_apb2enr, (handoff.rcc_apb2enr & RCC_APB2ENR_USBEN) != 0);
  cliPrintf("RCC APB3ENR  : 0x%08X\n", (int)handoff.rcc_apb3enr);
  cliPrintf("RCC CCIPR1   : 0x%08X\n", (int)handoff.rcc_ccipr1);
  cliPrintf("RCC RSR      : 0x%08X  (%s)\n", (int)handoff.rcc_rsr, hwInfoRsrStr(handoff.rcc_rsr, rsr_buf, sizeof(rsr_buf)));
  cliPrintf("FLASH ACR    : 0x%08X\n", (int)handoff.flash_acr);
  cliPrintf("ICACHE CR    : 0x%08X\n", (int)handoff.icache_cr);
  cliPrintf("USB CNTR     : 0x%08X\n", (int)handoff.usb_cntr);
  cliPrintf("USB BCDR     : 0x%08X\n", (int)handoff.usb_bcdr);
}

void hwInfoShowClock(void)
{
  const bsp_clock_t *clk = bspGetClock();
  bool lse_ready = bspLseIsReady();

  cliPrintf("SYSCLK    : %d Hz (%s)\n", (int)HAL_RCC_GetSYSCLKFreq(), hwInfoSwsStr(RCC->CFGR1));
  cliPrintf("HCLK      : %d Hz\n", (int)HAL_RCC_GetHCLKFreq());
  cliPrintf("HSE       : %s\n", clk->hse_ok ? "OK (48 MHz crystal)" : "FAIL");
  cliPrintf("CK48(USB) : %s\n", clk->ck48_src == HAL_RCC_CK48_CLK_SRC_HSE ? "HSE" : "HSIDIV3");
  cliPrintf("LSE       : %s", lse_ready ? "READY" : "NOT READY");
  if (lse_ready)
  {
    if (clk->lse_was_ready) cliPrintf(" (already running at boot)");
    else                    cliPrintf(" (ready at %d ms)", (int)clk->lse_ready_ms);
  }
  cliPrintf("\n");
}

/*
 * 시험 범위는 링커 기호로 정해지므로 리셋 뒤에도 같게 다시 구한다
 * (TinyUF2 가 NO_INIT 을 덮으면 magic 이 사라지므로 magic 에 기대지 않는다 — 22 에서 실제로 덮였다)
 */
static void hwInfoRamRange(uint32_t *p_begin, uint32_t *p_end)
{
  // ① NO_INIT 의 남는 자리 ② 힙 · 스택 예약 뒤 ~ MSP 아래 ③ NO_INIT 위 ~ RAM 끝 (쓰지 않는 1 KB)
  p_begin[0] = ((uint32_t)&_enoinit + 3) & ~3U;
  p_end[0]   = (uint32_t)&_noinit_end;
  p_begin[1] = ((uint32_t)&__StackLimit + 15) & ~15U;
  p_end[1]   = (uint32_t)&_estack - RAM_STACK_KEEP;
  p_begin[2] = (uint32_t)&_noinit_end;
  p_end[2]   = RAM_END;
}

static uint32_t hwInfoRamPattern(uint32_t addr)
{
  return 0xA5000000U ^ addr ^ (addr << 7);
}

void hwInfoRamFill(void)
{
  uint32_t r_begin[RAM_RANGE_CNT], r_end[RAM_RANGE_CNT];

  hwInfoRamRange(r_begin, r_end);
  for (int r = 0; r < RAM_RANGE_CNT; r++)
  {
    ram_test.r_begin[r] = r_begin[r];
    ram_test.r_end[r]   = r_end[r];
  }

  for (int r = 0; r < RAM_RANGE_CNT; r++)
  {
    for (uint32_t a = ram_test.r_begin[r]; a < ram_test.r_end[r]; a += 4)
    {
      *(volatile uint32_t *)a = hwInfoRamPattern(a);
    }
    cliPrintf("fill   : 0x%08X ~ 0x%08X (%d KB)\n", (int)ram_test.r_begin[r], (int)ram_test.r_end[r],
              (int)((ram_test.r_end[r] - ram_test.r_begin[r]) / 1024));
  }
  ram_test.magic = RAM_TEST_MAGIC;
  cliPrintf("now press RESET once, then run 'hwinfo ram check'\n");
}

void hwInfoRamCheck(void)
{
  uint32_t r_begin[RAM_RANGE_CNT], r_end[RAM_RANGE_CNT];

  hwInfoRamRange(r_begin, r_end);
  cliPrintf("record : magic 0x%08X (%s)\n", (int)ram_test.magic,
            ram_test.magic == RAM_TEST_MAGIC ? "kept" : "lost - NO_INIT overwritten after fill");
  {
    for (int r = 0; r < RAM_RANGE_CNT; r++)
    {
      uint32_t changed = 0;
      uint32_t run_begin = 0;
      uint32_t runs = 0;
      bool     in_run = false;

      cliPrintf("check  : 0x%08X ~ 0x%08X\n", (int)r_begin[r], (int)r_end[r]);
      for (uint32_t a = r_begin[r]; a <= r_end[r]; a += 4)
      {
        bool diff = (a < r_end[r]) && (*(volatile uint32_t *)a != hwInfoRamPattern(a));

        if (diff)
        {
          changed += 4;
          if (!in_run) { run_begin = a; in_run = true; }
        }
        else if (in_run)
        {
          if (runs < 16)
            cliPrintf("  changed 0x%08X ~ 0x%08X (%d B)\n", (int)run_begin, (int)a, (int)(a - run_begin));
          runs++;
          in_run = false;
        }
      }
      if (runs > 16) cliPrintf("  ... %d more runs\n", (int)(runs - 16));
      cliPrintf("  total changed : %d B\n", (int)changed);
    }
  }
  ram_test.magic = 0;
}

#ifdef _USE_HW_SWTIMER
static volatile uint32_t swtimer_test_cnt = 0;

static void hwInfoSwtimerFunc(void *arg)
{
  (void)arg;
  swtimer_test_cnt++;     // ISR 문맥 (틱 훅)
}

void hwInfoSwtimerTest(void)
{
  static swtimer_handle_t h = -1;
  uint32_t cnt_begin, ms_begin, cnt_end, ms_end;

  if (h < 0)
  {
    h = swtimerGetHandle();
    if (h < 0)
    {
      cliPrintf("no free swtimer handle\n");
      return;
    }
    swtimerSet(h, 100, LOOP_TIME, hwInfoSwtimerFunc, NULL);
  }

  swtimer_test_cnt = 0;
  swtimerStart(h);
  cnt_begin = swtimerGetCounter();
  ms_begin  = millis();
  delay(1000);
  cnt_end = swtimerGetCounter();
  ms_end  = millis();
  swtimerStop(h);

  cliPrintf("handle      : %d\n", (int)h);
  cliPrintf("counter     : %d ticks in %d ms (expect same)\n", (int)(cnt_end - cnt_begin), (int)(ms_end - ms_begin));
  cliPrintf("100ms loop  : %d calls in 1 s (expect 10)\n", (int)swtimer_test_cnt);
}
#endif

void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    hwInfoShowBoard();
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "handoff"))
  {
    hwInfoShowHandoff();
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "clock"))
  {
    hwInfoShowClock();
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "ram") && args->isStr(1, "fill"))
  {
    hwInfoRamFill();
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "ram") && args->isStr(1, "check"))
  {
    hwInfoRamCheck();
    ret = true;
  }

#ifdef _USE_HW_SWTIMER
  if (args->argc == 1 && args->isStr(0, "swtimer"))
  {
    hwInfoSwtimerTest();
    ret = true;
  }
#endif

  if (ret == false)
  {
    cliPrintf("hwinfo info\n");
    cliPrintf("hwinfo handoff\n");
    cliPrintf("hwinfo clock\n");
    cliPrintf("hwinfo ram fill|check\n");
#ifdef _USE_HW_SWTIMER
    cliPrintf("hwinfo swtimer\n");
#endif
  }
}
#endif

#endif

#include "flash.h"


#ifdef _USE_HW_FLASH
#include "cli.h"
#include "stm32c5xx_ll_icache.h"
#ifdef _USE_HW_QSPI
#include "qspi.h"
#endif


/*
 * 내장 플래시 (25) — NUCLEO flash.c 를 가져와 보호를 더했다.
 *
 * 거부하는 범위 (지우기 · 쓰기 모두, 페이지 · 쿼드워드마다 HAL 을 부르기 직전에 다시 검사한다)
 *   ① TinyUF2  0x0800_0000 ~ 0x0800_7FFF — 디버거가 없으므로 깨지면 ROM DFU 말고는 살릴 길이 없다
 *   ② 부트로더 0x0800_8000 ~ 0x0801_7FFF (42) — 부트로더는 UF2 로만 고친다 (40 1절)
 *   ③ 지금 돌고 있는 이미지 _fw_flash_begin ~ _fw_flash_end (페이지 단위로 넓힌다) — 자기를 지우면 멈춘다
 *   ④ 플래시 밖, 길이 0, 주소 넘침
 * 부트로더와 앱이 같은 규칙을 쓴다 (부트로더에게 ② · ③ 은 자기 자신).
 *
 * qspiGetAddr() (0x9000_0000) 부터는 외부 QSPI 로 넘긴다. 업데이트 코드가 내장 · 외장을 가리지 않고 같은 함수를 쓴다.
 */
#define FLASH_TINYUF2_BEGIN       0x08000000U
#define FLASH_TINYUF2_END         0x08008000U     // 이 주소 미만은 절대 건드리지 않는다
#define FLASH_BOOT_BEGIN          0x08008000U     // 우리 부트로더 64 KB (42)
#define FLASH_BOOT_END            0x08018000U

extern uint32_t _fw_flash_begin;
extern uint32_t _fw_flash_end;


// STM32C5A3 내장 플래시
//   - 전체 1MB, 2 뱅크(뱅크당 512KB)가 0x08000000 부터 연속 배치
//   - 페이지(=소거 단위) 8KB, 프로그램 단위는 쿼드워드(16byte)
//   - FLASH_SIZE 는 런타임에 FLASHSIZE_BASE 를 읽어 결정되므로
//     아래 매크로들도 상수가 아닌 런타임 식이다.
//
#define FLASH_ADDR_BASE           FLASH_BASE
#define FLASH_ADDR_END            (FLASH_BASE + FLASH_SIZE)
#define FLASH_BANK_ADDR(bank)     (FLASH_BASE + ((bank) * FLASH_BANK_SIZE))
#define FLASH_MAX_BANK            FLASH_BANK_NB
#define FLASH_MAX_PAGE            (FLASH_SIZE / FLASH_PAGE_SIZE)
#define FLASH_PAGE_ADDR(page)     (FLASH_BASE + ((page) * FLASH_PAGE_SIZE))
#define FLASH_WRITE_SIZE          16
#define FLASH_TIMEOUT_MS          1000


#if CLI_USE(HW_FLASH)
static void cliCmd(cli_args_t *args);
#endif
static bool flashIsAllowed(uint32_t addr, uint32_t length, const char **p_reason);
static bool flashRangeOverlap(uint32_t a_begin, uint32_t a_end, uint32_t b_begin, uint32_t b_end);
static bool flashInPage(uint32_t page_num, uint32_t addr, uint32_t length);
static bool flashIsUserAddr(uint32_t addr, uint32_t length);
static void flashInvalidateCache(void);
#ifdef _USE_HW_QSPI
static bool flashIsQspi(uint32_t addr, uint32_t length);
#endif

static bool is_init = false;
static hal_flash_handle_t hflash;




bool flashInit(void)
{
  bool ret = true;


  if (HAL_FLASH_Init(&hflash, HAL_FLASH) != HAL_OK)
  {
    ret = false;
  }

  // 프로그램 단위는 쿼드워드(16byte) 고정.
  //   HAL 은 프로그램 시작 주소가 항상 16byte 정렬일 것을 요구하므로
  //   더 작은 단위 모드를 써도 이득이 없다.
  //
  if (ret == true)
  {
    if (HAL_FLASH_SetProgrammingMode(&hflash, HAL_FLASH_PROGRAM_QUADWORD) != HAL_OK)
    {
      ret = false;
    }
  }

  is_init = ret;
  logPrintf("[%s] flashInit()\n", ret ? "OK":"E_");

#if CLI_USE(HW_FLASH)
  cliAdd("flash", cliCmd);
#endif
  return ret;
}

bool flashErase(uint32_t addr, uint32_t length)
{
  bool ret = false;

#ifdef _USE_HW_QSPI
  if (flashIsQspi(addr, length))
    return qspiErase(addr - qspiGetAddr(), length);
#endif

  if (is_init != true)
    return false;

  if (flashIsUserAddr(addr, length) != true)
    return false;

  if (HAL_FLASH_ITF_Unlock(HAL_FLASH) != HAL_OK)
    return false;

  // 뱅크는 주소 공간에서 연속이므로 페이지 인덱스만으로 순회한다.
  // 다만 HAL_FLASH_EraseByAddr() 은 뱅크를 걸치는 요청을 허용하지 않아
  // 한번에 한 페이지씩 소거한다.
  //
  for (uint32_t i = 0; i < FLASH_MAX_PAGE; i++)
  {
    if (flashInPage(i, addr, length) != true)
      continue;

    // 마지막 관문: 지울 페이지 자체를 다시 검사한다 (요청 범위 계산 실수 대비)
    if (flashIsAllowed(FLASH_PAGE_ADDR(i), FLASH_PAGE_SIZE, NULL) != true)
    {
      ret = false;
      break;
    }

    if (HAL_FLASH_EraseByAddr(&hflash, FLASH_PAGE_ADDR(i), FLASH_PAGE_SIZE, FLASH_TIMEOUT_MS) != HAL_OK)
    {
      ret = false;
      break;
    }
    ret = true;
  }

  HAL_FLASH_ITF_Lock(HAL_FLASH);

  flashInvalidateCache();

  return ret;
}

bool flashWrite(uint32_t addr, uint8_t *p_data, uint32_t length)
{
  bool     ret = true;
  uint32_t index;
  uint32_t write_length;
  uint32_t write_addr;
  uint32_t buf_[FLASH_WRITE_SIZE/4];
  uint8_t *buf = (uint8_t *)buf_;
  uint32_t offset;


#ifdef _USE_HW_QSPI
  if (flashIsQspi(addr, length))
    return qspiWrite(addr - qspiGetAddr(), p_data, length);
#endif

  if (is_init != true)
    return false;

  if (flashIsUserAddr(addr, length) != true)
    return false;

  if (HAL_FLASH_ITF_Unlock(HAL_FLASH) != HAL_OK)
    return false;

  index  = 0;
  offset = addr % FLASH_WRITE_SIZE;

  // 시작 주소가 쿼드워드 경계가 아니면 앞쪽 조각을 먼저 처리한다.
  //
  if (offset != 0)
  {
    write_addr   = addr - offset;
    write_length = constrain(FLASH_WRITE_SIZE - offset, 0, length);

    memcpy(&buf[0], (void *)write_addr, FLASH_WRITE_SIZE);
    memcpy(&buf[offset], &p_data[0], write_length);

    if (flashIsAllowed(write_addr, FLASH_WRITE_SIZE, NULL) != true || HAL_FLASH_ProgramByAddr(&hflash, write_addr, buf_, FLASH_WRITE_SIZE, FLASH_TIMEOUT_MS) != HAL_OK)
    {
      ret = false;
    }

    index += write_length;
  }

  while (ret == true && index < length)
  {
    write_addr   = addr + index;
    write_length = constrain(length - index, 0, FLASH_WRITE_SIZE);

    if (write_length == FLASH_WRITE_SIZE)
    {
      memcpy(&buf[0], &p_data[index], write_length);
    }
    else
    {
      // 마지막 조각은 쿼드워드에 못 미치므로 남는 부분은 기존 값을 유지한다.
      //
      memcpy(&buf[0], (void *)write_addr, FLASH_WRITE_SIZE);
      memcpy(&buf[0], &p_data[index], write_length);
    }

    if (flashIsAllowed(write_addr, FLASH_WRITE_SIZE, NULL) != true || HAL_FLASH_ProgramByAddr(&hflash, write_addr, buf_, FLASH_WRITE_SIZE, FLASH_TIMEOUT_MS) != HAL_OK)
    {
      ret = false;
      break;
    }

    index += write_length;
  }

  HAL_FLASH_ITF_Lock(HAL_FLASH);

  flashInvalidateCache();

  return ret;
}

bool flashRead(uint32_t addr, uint8_t *p_data, uint32_t length)
{
#ifdef _USE_HW_QSPI
  if (flashIsQspi(addr, length))
    return qspiRead(addr - qspiGetAddr(), p_data, length);
#endif

  memcpy(p_data, (const void *)addr, length);
  return true;
}

#ifdef _USE_HW_QSPI
bool flashIsQspi(uint32_t addr, uint32_t length)
{
  return addr >= qspiGetAddr() && addr - qspiGetAddr() + length <= qspiGetLength();
}
#endif

// 지우기 · 쓰기가 허용되는 범위인지 (실제로 쓰지 않는다). 거부 이유를 p_reason 에
//   보호 영역, 지금 돌고 있는 이미지, 플래시 밖은 거부한다
bool flashIsAllowed(uint32_t addr, uint32_t length, const char **p_reason)
{
  const char *reason    = NULL;
  uint32_t    end       = addr + length;
  uint32_t    img_begin = (uint32_t)&_fw_flash_begin & ~(FLASH_PAGE_SIZE - 1);
  uint32_t    img_end   = ((uint32_t)&_fw_flash_end + FLASH_PAGE_SIZE - 1) & ~(FLASH_PAGE_SIZE - 1);

  if (length == 0)
    reason = "length 0";
  else if (end < addr)
    reason = "address overflow";
  else if (addr < FLASH_ADDR_BASE || end > FLASH_ADDR_END)
    reason = "outside flash";
  else if (flashRangeOverlap(addr, end, FLASH_TINYUF2_BEGIN, FLASH_TINYUF2_END))
    reason = "TinyUF2 area (0x08000000~0x08007FFF)";
  else if (flashRangeOverlap(addr, end, FLASH_BOOT_BEGIN, FLASH_BOOT_END))
    reason = "bootloader area (0x08008000~0x08017FFF)";
  else if (flashRangeOverlap(addr, end, img_begin, img_end))
    reason = "running image";

  if (p_reason != NULL)
    *p_reason = (reason != NULL) ? reason : "ok";
  return reason == NULL;
}

bool flashRangeOverlap(uint32_t a_begin, uint32_t a_end, uint32_t b_begin, uint32_t b_end)
{
  // [a_begin, a_end) 와 [b_begin, b_end) 가 겹치나
  return (a_begin < b_end) && (b_begin < a_end);
}

bool flashIsUserAddr(uint32_t addr, uint32_t length)
{
  return flashIsAllowed(addr, length, NULL);
}

bool flashInPage(uint32_t page_num, uint32_t addr, uint32_t length)
{
  bool ret = false;

  uint32_t page_start;
  uint32_t page_end;
  uint32_t flash_start;
  uint32_t flash_end;


  page_start  = FLASH_PAGE_ADDR(page_num);
  page_end    = page_start + FLASH_PAGE_SIZE - 1;
  flash_start = addr;
  flash_end   = addr + length - 1;


  if (page_start >= flash_start && page_start <= flash_end)
  {
    ret = true;
  }

  if (page_end >= flash_start && page_end <= flash_end)
  {
    ret = true;
  }

  if (flash_start >= page_start && flash_start <= page_end)
  {
    ret = true;
  }

  if (flash_end >= page_start && flash_end <= page_end)
  {
    ret = true;
  }

  return ret;
}

// 플래시 내용이 바뀌면 ICACHE 에 남아있는 이전 데이터가 그대로 읽힐 수 있다.
// (ICACHE 는 코드 영역의 명령/리터럴 접근을 모두 캐싱한다)
//
void flashInvalidateCache(void)
{
  if (LL_ICACHE_IsEnabled(ICACHE) == 0U)
    return;

  LL_ICACHE_Invalidate(ICACHE);
  while (LL_ICACHE_IsActiveFlag_BUSY(ICACHE) != 0U)
  {
  }
  LL_ICACHE_ClearFlag_BSYEND(ICACHE);
}




#if CLI_USE(HW_FLASH)
#include "swtimer.h"

// 1 ms swtimer(틱 훅, ISR) 호출 사이의 가장 긴 간격 — 인터럽트가 멈춘 시간을 직접 본다
static volatile uint32_t gap_last = 0;
static volatile uint32_t gap_max  = 0;

static void flashGapISR(void *arg)
{
  uint32_t now = DWT->CYCCNT;
  uint32_t gap = now - gap_last;

  (void)arg;
  if (gap_last != 0 && gap > gap_max) gap_max = gap;
  gap_last = now;
}

static void flashGapReset(void)
{
  __disable_irq();
  gap_last = 0;
  gap_max  = 0;
  __enable_irq();
  delay(3);    // 기준점 잡기
}

static void flashCycleInit(void)
{
  DCB->DEMCR |= DCB_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

static uint32_t flashCycleToUs(uint32_t cycles)
{
  return cycles / (SystemCoreClock / 1000000U);
}

/*
 * 한 페이지로 지우기 · 쓰기 시간과 CPU 멈춤을 잰다.
 *   DWT 사이클 카운터는 CPU 가 멈춰도(같은 뱅크 읽기 대기) 계속 센다.
 *   HAL 틱(SysTick 인터럽트)은 CPU 가 멈추면 못 센다 → 두 값의 차이 = 놓친 틱 = 멈춤
 */
static void flashBench(uint32_t addr)
{
  static uint32_t buf[FLASH_PAGE_SIZE / 4];
  const char *reason;
  uint32_t c0, t0, c_erase, t_erase, c_write, t_write;
  uint32_t bad = 0;
  uint32_t bank = (addr - FLASH_ADDR_BASE) / FLASH_BANK_SIZE + 1;
  uint32_t run_bank = ((uint32_t)&_fw_flash_begin - FLASH_ADDR_BASE) / FLASH_BANK_SIZE + 1;

  addr &= ~(FLASH_PAGE_SIZE - 1);
  if (flashIsAllowed(addr, FLASH_PAGE_SIZE, &reason) != true)
  {
    cliPrintf("refused : 0x%08X (%s)\n", (int)addr, reason);
    return;
  }
  flashCycleInit();

  static swtimer_handle_t h = -1;
  uint32_t gap_erase, gap_write, gap_idle;
  if (h < 0)
  {
    h = swtimerGetHandle();
    if (h >= 0) swtimerSet(h, 1, LOOP_TIME, flashGapISR, NULL);
  }
  if (h >= 0) swtimerStart(h);

  flashGapReset();
  delay(20);
  gap_idle = gap_max;

  cliPrintf("page    : 0x%08X (bank %d, code runs in bank %d)\n", (int)addr, (int)bank, (int)run_bank);

  flashGapReset();
  c0 = DWT->CYCCNT; t0 = HAL_GetTick();
  bool ok_e = flashErase(addr, FLASH_PAGE_SIZE);
  c_erase = DWT->CYCCNT - c0; t_erase = HAL_GetTick() - t0;
  delay(2);
  gap_erase = gap_max;

  for (uint32_t i = 0; i < FLASH_PAGE_SIZE / 4; i++)
  {
    buf[i] = addr + i * 4;
  }
  flashGapReset();
  c0 = DWT->CYCCNT; t0 = HAL_GetTick();
  bool ok_w = flashWrite(addr, (uint8_t *)buf, FLASH_PAGE_SIZE);
  c_write = DWT->CYCCNT - c0; t_write = HAL_GetTick() - t0;
  delay(2);
  gap_write = gap_max;
  if (h >= 0) swtimerStop(h);

  for (uint32_t i = 0; i < FLASH_PAGE_SIZE / 4; i++)
  {
    if (((volatile uint32_t *)addr)[i] != addr + i * 4) bad++;
  }

  bool ok_e2 = flashErase(addr, FLASH_PAGE_SIZE);
  uint32_t not_blank = 0;
  for (uint32_t i = 0; i < FLASH_PAGE_SIZE / 4; i++)
  {
    if (((volatile uint32_t *)addr)[i] != 0xFFFFFFFFU) not_blank++;
  }

  cliPrintf("erase   : %s  %6d us  (tick %d ms)\n", ok_e ? "OK" : "FAIL", (int)flashCycleToUs(c_erase), (int)t_erase);
  cliPrintf("write 8K: %s  %6d us  (tick %d ms)  %d B/s\n", ok_w ? "OK" : "FAIL", (int)flashCycleToUs(c_write), (int)t_write,
            (int)((uint64_t)FLASH_PAGE_SIZE * 1000000U / (flashCycleToUs(c_write) + 1)));
  cliPrintf("verify  : %s (%d words differ)\n", bad == 0 ? "OK" : "FAIL", (int)bad);
  cliPrintf("erase 2 : %s, blank %s\n", ok_e2 ? "OK" : "FAIL", not_blank == 0 ? "OK" : "FAIL");
  cliPrintf("max tick gap: idle %d us, erase %d us, write %d us (1000 = no stall)\n",
            (int)flashCycleToUs(gap_idle), (int)flashCycleToUs(gap_erase), (int)flashCycleToUs(gap_write));
}

void cliCmd(cli_args_t *args)
{
  bool ret = false;
  uint32_t addr;
  uint32_t length;
  uint32_t pre_time;
  const char *reason;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    cliPrintf("flash size    : %d KB\n", (int)(FLASH_SIZE/1024));
    cliPrintf("flash bank    : %d x %d KB\n", (int)FLASH_MAX_BANK, (int)(FLASH_BANK_SIZE/1024));
    cliPrintf("flash page    : %d KB, %d ea\n", (int)(FLASH_PAGE_SIZE/1024), (int)FLASH_MAX_PAGE);
    cliPrintf("flash write   : %d bytes\n", FLASH_WRITE_SIZE);
    for (uint32_t i = 0; i < FLASH_MAX_BANK; i++)
    {
      cliPrintf("flash addr b%d : 0x%08X\n", (int)i + 1, (int)FLASH_BANK_ADDR(i));
    }
    cliPrintf("protected     : 0x%08X ~ 0x%08X TinyUF2\n", FLASH_TINYUF2_BEGIN, FLASH_TINYUF2_END - 1);
    cliPrintf("protected     : 0x%08X ~ 0x%08X bootloader\n", FLASH_BOOT_BEGIN, FLASH_BOOT_END - 1);
    cliPrintf("protected     : 0x%08X ~ 0x%08X running image (page aligned)\n",
              (int)((uint32_t)&_fw_flash_begin & ~(FLASH_PAGE_SIZE - 1)),
              (int)((((uint32_t)&_fw_flash_end + FLASH_PAGE_SIZE - 1) & ~(FLASH_PAGE_SIZE - 1)) - 1));
    ret = true;
  }

  // 실제로 쓰지 않고 허용 여부만 본다 (보호 시험용)
  if (args->argc == 3 && args->isStr(0, "allow"))
  {
    addr   = (uint32_t)args->getData(1);
    length = (uint32_t)args->getData(2);
    bool ok = flashIsAllowed(addr, length, &reason);
    cliPrintf("0x%08X + %d : %s (%s)\n", (int)addr, (int)length, ok ? "ALLOW" : "REFUSE", reason);
    ret = true;
  }

  if (args->argc == 3 && args->isStr(0, "read"))
  {
    addr   = (uint32_t)args->getData(1);
    length = (uint32_t)args->getData(2);
    for (uint32_t i = 0; i < length; i += 4)
    {
      if ((i % 16) == 0) cliPrintf("%s0x%08X :", i ? "\n" : "", (int)(addr + i));
      cliPrintf(" %08X", (int)*(volatile uint32_t *)(addr + i));
    }
    cliPrintf("\n");
    ret = true;
  }

  if (args->argc == 3 && args->isStr(0, "erase"))
  {
    addr   = (uint32_t)args->getData(1);
    length = (uint32_t)args->getData(2);
    if (flashIsAllowed(addr, length, &reason) != true)
    {
      cliPrintf("refused : %s\n", reason);
    }
    else
    {
      pre_time = millis();
      bool ok = flashErase(addr, length);
      cliPrintf("erase 0x%08X len %d : %s %d ms\n", (int)addr, (int)length, ok ? "OK" : "FAIL", (int)(millis() - pre_time));
    }
    ret = true;
  }

  if (args->argc == 3 && args->isStr(0, "write"))
  {
    uint32_t data;

    addr = (uint32_t)args->getData(1);
    data = (uint32_t)args->getData(2);
    if (flashIsAllowed(addr, 4, &reason) != true)
    {
      cliPrintf("refused : %s\n", reason);
    }
    else
    {
      bool ok = flashWrite(addr, (uint8_t *)&data, 4);
      cliPrintf("write 0x%08X = 0x%08X : %s\n", (int)addr, (int)data, ok ? "OK" : "FAIL");
    }
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "bench"))
  {
    flashBench((uint32_t)args->getData(1));
    ret = true;
  }

  if (ret == false)
  {
    cliPrintf("flash info\n");
    cliPrintf("flash allow [addr] [length]   (check only)\n");
    cliPrintf("flash read  [addr] [length]\n");
    cliPrintf("flash erase [addr] [length]\n");
    cliPrintf("flash write [addr] [data32]\n");
    cliPrintf("flash bench [page addr]       (erase, write 8K, verify, erase)\n");
  }
}
#endif

#endif

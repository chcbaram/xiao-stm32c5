#include "upd.h"
#include "cli.h"
#include "qspi.h"
#include "flash.h"
#include "util_core.h"


#ifdef _USE_HW_UPD


/*
 * 업데이트 상태 기록 (46, 40 4절) — 외부 QSPI 플래시의 4 KB 두 칸에 번갈아 쓴다.
 * 부트로더(stm32c5-boot)와 앱(stm32c5-fw)에 같은 파일을 둔다. 고치면 둘 다 고친다.
 *
 *   읽기  rec_crc 가 맞는 칸 중 seq 가 큰 쪽. 둘 다 깨졌으면 NONE (seq 0)
 *   쓰기  최신이 아닌 칸을 지우고 seq + 1 로 쓴다. 어느 순간 꺼져도 직전 기록 하나는 남는다
 *
 * 새 이미지 · 백업 슬롯은 hw_def.h 의 FLASH_ADDR_UPDATE · FLASH_ADDR_BACKUP (QSPI 0x01_0000 · 0x11_0000).
 */

#define UPD_MAGIC           0x20445055U     // "UPD "
#define UPD_QSPI_ADDR_A     0x00000000U
#define UPD_QSPI_ADDR_B     0x00001000U
#define UPD_CRC_BUF_SIZE    512


#if CLI_USE(HW_UPD)
static void cliCmd(cli_args_t *args);
#endif
static bool updReadSlot(uint32_t addr, upd_state_t *p_state);

static bool        is_init  = false;
static upd_state_t upd_cur;
static int8_t      cur_slot = -1;           // 최신 칸 (0 = A, 1 = B, -1 = 둘 다 없음)

static const uint32_t slot_addr[2] = {UPD_QSPI_ADDR_A, UPD_QSPI_ADDR_B};

static const char *state_str[UPD_STATE_MAX] =
  {
    "NONE",
    "RECEIVING",
    "READY",
    "COPYING",
    "VERIFY",
    "ROLLBACK",
  };

static const char *result_str[UPD_RESULT_MAX] =
  {
    "none",
    "ok",
    "new image crc error",
    "backup error",
    "copy error",
    "rollback",
  };




bool updInit(void)
{
  upd_state_t st[2];
  bool        valid[2];


  if (qspiIsInit() != true)
  {
    logPrintf("[E_] updInit()\n");
    logPrintf("     no qspi\n");
#if CLI_USE(HW_UPD)
    cliAdd("upd", cliCmd);
#endif
    return false;
  }

  for (int i = 0; i < 2; i++)
    valid[i] = updReadSlot(slot_addr[i], &st[i]);

  memset(&upd_cur, 0, sizeof(upd_cur));
  cur_slot = -1;
  if (valid[0] && (!valid[1] || st[0].seq >= st[1].seq)) cur_slot = 0;
  else if (valid[1])                                     cur_slot = 1;
  if (cur_slot >= 0)
    upd_cur = st[cur_slot];

  is_init = true;
  logPrintf("[OK] updInit()\n");
  logPrintf("     state %s, seq %d, last %s\n",
            updStateStr(upd_cur.state), (int)upd_cur.seq, updResultStr(upd_cur.last_result));

#if CLI_USE(HW_UPD)
  cliAdd("upd", cliCmd);
#endif
  return true;
}

bool updIsInit(void)
{
  return is_init;
}

bool updGetState(upd_state_t *p_state)
{
  if (is_init != true)
    return false;

  *p_state = upd_cur;
  return true;
}

bool updSetState(upd_state_t *p_state)
{
  int8_t      next;
  upd_state_t st;


  if (is_init != true)
    return false;

  next         = (cur_slot == 0) ? 1 : 0;
  st           = *p_state;
  st.magic     = UPD_MAGIC;
  st.seq       = upd_cur.seq + 1;
  st.new_version[sizeof(st.new_version) - 1] = 0;
  st.rec_crc   = utilCalcCRC(0, (uint8_t *)&st, sizeof(st) - 4);

  if (qspiErase(slot_addr[next], QSPI_SECTOR_SIZE) != true)
    return false;
  if (qspiWrite(slot_addr[next], (uint8_t *)&st, sizeof(st)) != true)
    return false;
  if (updReadSlot(slot_addr[next], &st) != true || st.seq != upd_cur.seq + 1)
    return false;

  upd_cur  = st;
  cur_slot = next;
  *p_state = st;
  return true;
}

const char *updStateStr(uint32_t state)
{
  return state < UPD_STATE_MAX ? state_str[state] : "?";
}

const char *updResultStr(uint32_t result)
{
  return result < UPD_RESULT_MAX ? result_str[result] : "?";
}

// [addr, addr + length) 의 CRC-16 (TAG 와 같은 계산). 내장 · 외장 어디든 (flashRead)
bool updCalcCrc(uint32_t addr, uint32_t length, uint16_t *p_crc)
{
  static uint8_t buf[UPD_CRC_BUF_SIZE];     // cmd 스레드 스택(1.5 KB)에 두지 않는다
  uint16_t crc = 0;
  uint32_t n;


  for (uint32_t i = 0; i < length; i += n)
  {
    n = constrain(length - i, 0, UPD_CRC_BUF_SIZE);
    if (flashRead(addr + i, buf, n) != true)
      return false;
    crc = utilCalcCRC(crc, buf, n);
  }
  *p_crc = crc;
  return true;
}

bool updReadSlot(uint32_t addr, upd_state_t *p_state)
{
  if (qspiRead(addr, (uint8_t *)p_state, sizeof(upd_state_t)) != true)
    return false;
  if (p_state->magic != UPD_MAGIC)
    return false;
  if (p_state->rec_crc != utilCalcCRC(0, (uint8_t *)p_state, sizeof(upd_state_t) - 4))
    return false;
  return true;
}


#if CLI_USE(HW_UPD)
void cliCmd(cli_args_t *args)
{
  bool        ret = false;
  upd_state_t st;


  if (updIsInit() != true)
  {
    cliPrintf("upd not init (no qspi)\n");
    return;
  }

  if (args->argc == 1 && args->isStr(0, "info"))
  {
    updGetState(&st);
    cliPrintf("slot      : %s  seq %d\n", cur_slot < 0 ? "none" : (cur_slot == 0 ? "A" : "B"), (int)st.seq);
    cliPrintf("state     : %s\n", updStateStr(st.state));
    cliPrintf("new       : %d B  crc 0x%04X  %s\n", (int)st.new_size, (unsigned)st.new_crc, st.new_version);
    cliPrintf("backup    : %d B  crc 0x%04X\n", (int)st.bak_size, (unsigned)st.bak_crc);
    cliPrintf("last      : %s  (%d ms)\n", updResultStr(st.last_result), (int)st.apply_ms);
    ret = true;
  }

  // 시험용: 상태만 바꾼다. "copying" 은 옮기다 전원이 꺼진 것과 같다
  if (args->argc == 2 && args->isStr(0, "set"))
  {
    updGetState(&st);
    for (uint32_t i = 0; i < UPD_STATE_MAX; i++)
    {
      if (strcasecmp(args->getStr(1), state_str[i]) == 0)
      {
        st.state = i;
        cliPrintf("%s -> %s\n", updStateStr(i), updSetState(&st) ? "OK" : "FAIL");
        ret = true;
      }
    }
  }

  if (args->argc == 2 && args->isStr(0, "crc"))
  {
    uint16_t crc;
    uint32_t addr = args->isStr(1, "bak") ? FLASH_ADDR_BACKUP : FLASH_ADDR_UPDATE;
    uint32_t size = args->isStr(1, "bak") ? upd_cur.bak_size : upd_cur.new_size;
    uint32_t pre_time = millis();

    if (updCalcCrc(addr, size, &crc))
      cliPrintf("crc       : 0x%08X %d B  0x%04X  (%d ms)\n", (unsigned)addr, (int)size, crc, (int)(millis() - pre_time));
    else
      cliPrintf("crc       : read fail\n");
    ret = true;
  }

  if (ret == false)
  {
    cliPrintf("upd info\n");
    cliPrintf("upd set none|ready|copying\n");
    cliPrintf("upd crc new|bak\n");
  }
}
#endif

#endif

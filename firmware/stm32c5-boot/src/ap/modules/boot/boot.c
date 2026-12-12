#include "boot/boot.h"
#include "module.h"
#include "util_core.h"
#include "usb/usb.h"


/*
 * boot — 앱을 검사하고 넘어갈지 머물지 정한다 (42, 40 3절 · 6절)
 *
 *   내장 플래시 앱 영역 (hw_def.h)
 *     FLASH_ADDR_TAG    0x0801_8000  TAG 8 KB  firm_tag_t. 페이지 하나라 앱을 건드리지 않고 지우고 쓴다
 *     FLASH_ADDR_FIRM   0x0801_A000  VECTOR 1 KB
 *     + FLASH_SIZE_VEC  0x0801_A400  firm_ver_t, 그 뒤 코드
 *
 *   판정 (bootVerifyFirm)
 *     TAG magic · tag_crc · fw_addr · fw_size 범위 → firm_ver_t.firm_size == fw_size (옛 TAG 거르기)
 *     → 이미지 CRC-16 (utilCalcCRC, PC 의 tools/mkfwtag.py 와 같다) → firm_ver_t.firm_addr == FLASH_ADDR_FIRM
 *
 *   부팅 때 (bootModuleInit, 우선순위 HIGH — USB 를 켜기 전)
 *     ⓪ 외부 플래시 상태 기록이 READY · COPYING 이면 새 이미지를 옮긴다 (bootUpdate, 46)
 *     ① 앱이 남긴 부팅 요청 (reset boot → 백업 레지스터 MODE_BIT_BOOT) → 머문다
 *     ② 판정 실패 → 머문다
 *     ③ 맞으면 점프. USB 를 한 번도 켜지 않았으므로 PC 에는 부트로더가 보이지 않는다
 *   머물 때만 resetCommit() 으로 리셋 원인을 기록한다. 점프할 때는 앱의 resetInit() 이 읽는다.
 *
 *   FRDM-IMXRT1186 rt1180-boot boot.c 를 내장 플래시(메모리로 바로 읽는다)에 맞게 고쳤다.
 */
#define BOOT_COPY_BUF_SIZE    1024      // 쿼드워드(16 B)의 배수


#if CLI_USE(HW_BOOT)
static void cliCmd(cli_args_t *args);
#endif
static bool bootModuleInit(void);
static void bootUpdate(void);
static bool bootBackupFirm(upd_state_t *p_st);
static bool bootCopyFirm(upd_state_t *p_st);
static bool bootRead(uint32_t addr, void *p_data, uint32_t length);
static const char *bootImgStr(BootImgType_t img);

static uint8_t copy_buf[BOOT_COPY_BUF_SIZE];
static bool    is_stay = false;     // 판정에서 머물기로 했다 (그 뒤의 점프는 boot jump · FW_JUMP)


MODULE_DEF(boot)
{
  .name     = "boot",
  .priority = MODULE_PRI_HIGH,
  .init     = bootModuleInit
};




static bool bootModuleInit(void)
{
  BootImgType_t img;
  uint32_t      pre_time;


#if CLI_USE(HW_BOOT)
  cliAdd("boot", cliCmd);
#endif

  bootUpdate();

  pre_time = millis();
  img      = bootVerifyFirm();
  logPrintf("[  ] boot : app %s (%d ms)\n", bootImgStr(img), (int)(millis() - pre_time));

  if (resetGetBootMode() & (1 << MODE_BIT_BOOT))
  {
    logPrintf("[  ] boot : stay (boot request)\n");
  }
  else if (img != BOOT_IMG_TAG)
  {
    logPrintf("[  ] boot : stay (no valid app)\n");
  }
  else
  {
    bootJumpFirm();     // 돌아오면 실패
    logPrintf("[  ] boot : stay (jump failed)\n");
  }

  // 머문다. 리셋 원인을 이제 기록한다 (점프했다면 앱이 했을 일)
  is_stay = true;
  resetCommit();
  return true;
}

BootImgType_t bootVerifyFirm(void)
{
  firm_tag_t tag;
  firm_ver_t ver;
  uint16_t   crc;
  bool       has_ver;


  has_ver = bootGetVer(&ver);

  if (bootGetTag(&tag) != true)
  {
    return has_ver ? BOOT_IMG_VER : BOOT_IMG_NONE;
  }

  // 이미지가 신고한 크기와 다르면 옛 TAG 다 (앱만 새로 쓰고 TAG 는 그대로인 경우)
  if (has_ver != true || ver.firm_size != tag.fw_size)
  {
    return has_ver ? BOOT_IMG_VER : BOOT_IMG_NONE;
  }

  // 내장 플래시는 메모리로 바로 읽힌다
  crc = utilCalcCRC(0, (uint8_t *)FLASH_ADDR_FIRM, tag.fw_size);
  if (crc != tag.fw_crc)
  {
    return BOOT_IMG_VER;
  }

  if (ver.firm_addr != FLASH_ADDR_FIRM)
  {
    return BOOT_IMG_VER;
  }

  return BOOT_IMG_TAG;
}

bool bootJumpFirm(void)
{
  firm_ver_t ver;


  if (bootVerifyFirm() != BOOT_IMG_TAG || bootGetVer(&ver) != true)
  {
    logPrintf("[E_] bootJumpFirm() - no valid image\n");
    return false;
  }

  logPrintf("[  ] jump : 0x%08X  %s %s\n", (unsigned)ver.firm_addr, ver.name_str, ver.version_str);

  // 머문 뒤의 점프는 리셋이 아니다. 앱이 원인을 PIN 으로 오해하지 않게 JUMP 를 남긴다 (44)
  if (is_stay)
    resetMarkReason(RESET_BIT_JUMP);

  bspJumpToApp(ver.firm_addr);
  return false;
}

bool bootGetTag(firm_tag_t *p_tag)
{
  if (bootRead(FLASH_ADDR_TAG, p_tag, sizeof(firm_tag_t)) != true)
    return false;
  if (p_tag->magic_number != TAG_MAGIC_NUMBER)
    return false;
  if (p_tag->tag_crc != utilCalcCRC(0, (uint8_t *)p_tag, sizeof(firm_tag_t) - 4))
    return false;
  if (p_tag->fw_addr != FLASH_ADDR_FIRM)
    return false;
  if (p_tag->fw_size == 0 || p_tag->fw_size > FLASH_SIZE_FIRM)
    return false;
  return true;
}

bool bootGetVer(firm_ver_t *p_ver)
{
  if (bootRead(FLASH_ADDR_FIRM + FLASH_SIZE_VEC, p_ver, sizeof(firm_ver_t)) != true)
    return false;

  // 이름 · 판 글자가 끝나지 않은 채 오면 찍을 때 넘친다
  p_ver->version_str[sizeof(p_ver->version_str) - 1] = 0;
  p_ver->name_str[sizeof(p_ver->name_str) - 1]       = 0;

  return p_ver->magic_number == VERSION_MAGIC_NUMBER;
}

bool bootWriteTag(uint32_t fw_size, uint16_t *p_crc)
{
  firm_tag_t tag;


  if (fw_size == 0 || fw_size > FLASH_SIZE_FIRM)
    return false;

  memset(&tag, 0, sizeof(tag));
  tag.magic_number = TAG_MAGIC_NUMBER;
  tag.fw_addr      = FLASH_ADDR_FIRM;
  tag.fw_size      = fw_size;
  tag.fw_crc       = utilCalcCRC(0, (uint8_t *)FLASH_ADDR_FIRM, fw_size);
  tag.tag_crc      = utilCalcCRC(0, (uint8_t *)&tag, sizeof(tag) - 4);

  if (flashErase(FLASH_ADDR_TAG, FLASH_SIZE_TAG) != true)
    return false;
  if (flashWrite(FLASH_ADDR_TAG, (uint8_t *)&tag, sizeof(tag)) != true)
    return false;

  if (p_crc != NULL)
    *p_crc = tag.fw_crc;
  return true;
}




/*
 * 새 이미지 옮기기 (46, 40 4절 · 5절). USB 를 열기 전이라 LED 로만 알린다 (옮기는 동안 조각마다 토글).
 *
 *   READY     슬롯 CRC 재확인 → 지금 앱(TAG 맞을 때)을 백업 슬롯에 → COPYING
 *   COPYING   TAG 지우기 → 앱 영역 지우기 → 슬롯에서 옮기기 → 내장 CRC 확인 → TAG → NONE (ok)
 *             옮기다 꺼지면 다음 부팅에 COPYING 부터 다시 한다. 백업은 다시 뜨지 않는다
 *   그 밖     하지 않는다. RECEIVING 은 받다 끊긴 것이라 무시한다. VERIFY · ROLLBACK 은 47
 */
static void bootUpdate(void)
{
  upd_state_t st;
  uint16_t    crc;
  uint32_t    pre_time;


  if (updGetState(&st) != true)
  {
    logPrintf("[E_] boot : no update state (qspi)\n");
    return;
  }
  if (st.state != UPD_STATE_READY && st.state != UPD_STATE_COPYING)
    return;

  pre_time = millis();
  logPrintf("[  ] boot : update %s, new %d B crc 0x%04X %s\n",
            updStateStr(st.state), (int)st.new_size, (unsigned)st.new_crc, st.new_version);

  if (st.new_size == 0 || st.new_size > FLASH_SIZE_FIRM
      || updSlotCrc(QSPI_ADDR_NEW, st.new_size, &crc) != true || crc != st.new_crc)
  {
    logPrintf("[E_] boot : new image crc error\n");
    st.state       = UPD_STATE_NONE;
    st.last_result = UPD_RESULT_NEW_CRC;
    updSetState(&st);
    return;
  }

  if (st.state == UPD_STATE_READY)
  {
    if (bootBackupFirm(&st) != true)
    {
      st.state       = UPD_STATE_NONE;
      st.last_result = UPD_RESULT_BAK_ERR;
      updSetState(&st);
      return;
    }
    st.state = UPD_STATE_COPYING;
    if (updSetState(&st) != true)
      return;
  }

  st.state       = UPD_STATE_NONE;
  st.last_result = bootCopyFirm(&st) ? UPD_RESULT_OK : UPD_RESULT_COPY_ERR;
  st.apply_ms    = millis() - pre_time;
  updSetState(&st);
  logPrintf("[%s] boot : update %s, %d ms\n", st.last_result == UPD_RESULT_OK ? "  ":"E_",
            updResultStr(st.last_result), (int)st.apply_ms);
}

// 지금 앱을 백업 슬롯에. 앱이 TAG 판정에 실패하면 백업 없이 간다 (되돌릴 수 없다, bak_size = 0)
static bool bootBackupFirm(upd_state_t *p_st)
{
  firm_tag_t tag;
  uint16_t   crc;


  p_st->bak_size = 0;
  p_st->bak_crc  = 0;

  if (bootVerifyFirm() != BOOT_IMG_TAG || bootGetTag(&tag) != true)
  {
    logPrintf("[  ] boot : no valid app, no backup\n");
    return true;
  }

  if (qspiErase(QSPI_ADDR_BAK, tag.fw_size) != true)
    return false;
  if (qspiWrite(QSPI_ADDR_BAK, (const uint8_t *)FLASH_ADDR_FIRM, tag.fw_size) != true)
    return false;
  if (updSlotCrc(QSPI_ADDR_BAK, tag.fw_size, &crc) != true || crc != tag.fw_crc)
  {
    logPrintf("[E_] boot : backup crc error\n");
    return false;
  }

  p_st->bak_size = tag.fw_size;
  p_st->bak_crc  = tag.fw_crc;
  logPrintf("[  ] boot : backup %d B crc 0x%04X\n", (int)tag.fw_size, (unsigned)tag.fw_crc);
  return true;
}

static bool bootCopyFirm(upd_state_t *p_st)
{
  uint32_t n;
  uint16_t crc;


  // TAG 부터 지운다. 옮기다 꺼져도 반쯤 쓴 앱으로 점프하지 않는다
  if (flashErase(FLASH_ADDR_TAG, FLASH_SIZE_TAG) != true)
    return false;
  if (flashErase(FLASH_ADDR_FIRM, p_st->new_size) != true)
    return false;

  for (uint32_t i = 0; i < p_st->new_size; i += n)
  {
    n = constrain(p_st->new_size - i, 0, BOOT_COPY_BUF_SIZE);
    if (qspiRead(QSPI_ADDR_NEW + i, copy_buf, n) != true)
      return false;
    if (flashWrite(FLASH_ADDR_FIRM + i, copy_buf, n) != true)
      return false;
    if ((i % (8 * BOOT_COPY_BUF_SIZE)) == 0)
      ledToggle(_DEF_LED1);
  }

  if (bootWriteTag(p_st->new_size, &crc) != true)
    return false;
  if (crc != p_st->new_crc)
  {
    logPrintf("[E_] boot : copy crc 0x%04X != 0x%04X\n", crc, (unsigned)p_st->new_crc);
    flashErase(FLASH_ADDR_TAG, FLASH_SIZE_TAG);
    return false;
  }
  return true;
}

static bool bootRead(uint32_t addr, void *p_data, uint32_t length)
{
  if (addr < FLASH_ADDR_TAG || addr + length > FLASH_ADDR_FIRM + FLASH_SIZE_FIRM)
    return false;

  memcpy(p_data, (const void *)addr, length);
  return true;
}

static const char *bootImgStr(BootImgType_t img)
{
  switch (img)
  {
    case BOOT_IMG_TAG: return "TAG (valid)";
    case BOOT_IMG_VER: return "VER (no or wrong TAG)";
    case BOOT_IMG_RAW: return "RAW";
    default:           return "NONE";
  }
}


#if CLI_USE(HW_BOOT)
void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    firm_tag_t    tag;
    firm_ver_t    ver;
    uint32_t      pre_time;
    BootImgType_t img;

    if (bootGetVer(&ver) == true)
    {
      cliPrintf("ver  : %s %s\n", ver.name_str, ver.version_str);
      cliPrintf("       addr 0x%08X  size %d\n", (unsigned)ver.firm_addr, (int)ver.firm_size);
    }
    else
    {
      cliPrintf("ver  : none\n");
    }

    if (bootGetTag(&tag) == true)
    {
      cliPrintf("tag  : addr 0x%08X  size %d  crc 0x%04X\n",
                (unsigned)tag.fw_addr, (int)tag.fw_size, (unsigned)tag.fw_crc);
    }
    else
    {
      cliPrintf("tag  : none\n");
    }

    pre_time = millis();
    img      = bootVerifyFirm();
    cliPrintf("img  : %s  (%d ms)\n", bootImgStr(img), (int)(millis() - pre_time));
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "jump"))
  {
    cliPrintf("jump...\n");
    delay(50);              // 위 글자가 PC 로 나가게
    usbDeInit();            // 앱이 USB 를 처음부터 연다. 열린 채 넘기지 않는다 (40 7절)
    bootJumpFirm();         // 성공하면 돌아오지 않는다
    cliPrintf("jump failed\n");
    ret = true;
  }

  if (ret == false)
  {
    cliPrintf("boot info\n");
    cliPrintf("boot jump\n");
  }
}
#endif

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
 *   부팅 판정은 ap.c 의 bootUp() 이 한다 (FRDM 과 같다). 이 모듈은 수단만 준다:
 *     bootIsUpdate()    외부 플래시 상태 기록이 READY · COPYING 인가 (옮길 새 이미지가 있다, 46)
 *     bootUpdateFirm()  새 이미지를 옮긴다 (err_code)
 *     bootVerifyFirm()  위 판정
 *     bootJumpFirm()    앱 검사 → 점프 (USB 를 닫고). 돌아오면 err_code
 *
 *   FRDM-IMXRT1186 rt1180-boot boot.c 를 내장 플래시(메모리로 바로 읽는다)에 맞게 고쳤다.
 */
#define BOOT_COPY_BUF_SIZE    1024      // 쿼드워드(16 B)의 배수


#if CLI_USE(HW_BOOT)
static void cliCmd(cli_args_t *args);
#endif
static bool bootModuleInit(void);
static bool bootBackupFirm(upd_state_t *p_st);
static bool bootCopyFirm(upd_state_t *p_st);
static bool bootCopy(uint32_t dst_addr, uint32_t src_addr, uint32_t length);
static bool bootRead(uint32_t addr, void *p_data, uint32_t length);

static uint8_t copy_buf[BOOT_COPY_BUF_SIZE];


MODULE_DEF(boot)
{
  .name     = "boot",
  .priority = MODULE_PRI_NORMAL,
  .init     = bootModuleInit
};




bool bootModuleInit(void)
{
#if CLI_USE(HW_BOOT)
  cliAdd("boot", cliCmd);
#endif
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
  if (updCalcCrc(FLASH_ADDR_FIRM, tag.fw_size, &crc) != true || crc != tag.fw_crc)
  {
    return BOOT_IMG_VER;
  }

  if (ver.firm_addr != FLASH_ADDR_FIRM)
  {
    return BOOT_IMG_VER;
  }

  return BOOT_IMG_TAG;
}

/*
 * 앱 검사 → 맞으면 점프 (apm32e103-kit · FRDM 과 같다). 앱 검사는 여기서 한 번만 한다.
 * 돌아오면 실패다: ERR_BOOT_INVALID_FW (판정이 TAG 가 아니다)
 */
uint16_t bootJumpFirm(void)
{
  firm_ver_t    ver;
  BootImgType_t img;
  uint32_t      pre_time;


  pre_time = millis();
  img      = bootVerifyFirm();
  logPrintf("[  ] boot : app %s (%d ms)\n", bootImgStr(img), (int)(millis() - pre_time));

  if (img != BOOT_IMG_TAG || bootGetVer(&ver) != true)
  {
    return ERR_BOOT_INVALID_FW;
  }

  logPrintf("[  ] jump : 0x%08X  %s %s\n", (unsigned)ver.firm_addr, ver.name_str, ver.version_str);

  // 머문 뒤의 점프(boot jump · FW_JUMP)는 리셋이 아니다. 머물 때 원인을 지웠으므로(resetCommit)
  // 앱이 원인을 비었거나 PIN 으로 오해하지 않게 JUMP 를 남긴다 (44). 바로 점프는 원래 원인 그대로
  if (resetIsCommit())
    resetMarkReason(RESET_BIT_JUMP);

  // 앱이 USB 를 처음부터 연다. 열린 채 넘기지 않는다 (40 7절). 켜기 전(바로 점프)이면 블록 리셋만 한다
  usbDeInit();
  bspJumpToApp(ver.firm_addr);
  return ERR_BOOT_JUMP_TO_FW;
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
  uint16_t   crc;


  if (fw_size == 0 || fw_size > FLASH_SIZE_FIRM)
    return false;
  if (updCalcCrc(FLASH_ADDR_FIRM, fw_size, &crc) != true)
    return false;

  memset(&tag, 0, sizeof(tag));
  tag.magic_number = TAG_MAGIC_NUMBER;
  tag.fw_addr      = FLASH_ADDR_FIRM;
  tag.fw_size      = fw_size;
  tag.fw_crc       = crc;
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
 *   그 밖     옮길 것이 없다 (bootIsUpdate() 가 거짓). RECEIVING 은 받다 끊긴 것이라 무시한다. VERIFY · ROLLBACK 은 47
 *
 * 돌려주는 값: OK · ERR_BOOT_FW_CRC (새 이미지) · ERR_BOOT_FLASH_WRITE (백업 · 옮기기) · ERR_BOOT_FLASH_READ (상태)
 * 새 이미지 CRC · 백업 실패면 지금 앱을 건드리지 않았다. 옮기다 실패하면 앱 영역이 지워져 있을 수 있다.
 * 결과는 상태 기록의 last_result 에도 남는다 (upd info).
 */
bool bootIsUpdate(void)
{
  upd_state_t st;

  if (updGetState(&st) != true)
    return false;
  return st.state == UPD_STATE_READY || st.state == UPD_STATE_COPYING;
}

uint16_t bootUpdateFirm(void)
{
  upd_state_t st;
  uint16_t    crc;
  uint32_t    pre_time;


  if (updGetState(&st) != true)
    return ERR_BOOT_FLASH_READ;
  if (st.state != UPD_STATE_READY && st.state != UPD_STATE_COPYING)
    return ERR_BOOT_INVALID_FW;

  pre_time = millis();
  logPrintf("[  ] boot : update %s, new %d B crc 0x%04X %s\n",
            updStateStr(st.state), (int)st.new_size, (unsigned)st.new_crc, st.new_version);

  // 슬롯의 새 이미지를 다시 확인한다. 틀리면 지금 앱을 건드리지 않는다
  if (st.new_size == 0 || st.new_size > FLASH_SIZE_FIRM
      || updCalcCrc(FLASH_ADDR_UPDATE, st.new_size, &crc) != true || crc != st.new_crc)
  {
    st.state       = UPD_STATE_NONE;
    st.last_result = UPD_RESULT_NEW_CRC;
    updSetState(&st);
    return ERR_BOOT_FW_CRC;
  }

  // READY : 지금 앱을 백업 슬롯에. 실패하면 지금 앱을 건드리지 않는다
  if (st.state == UPD_STATE_READY)
  {
    if (bootBackupFirm(&st) != true)
    {
      st.state       = UPD_STATE_NONE;
      st.last_result = UPD_RESULT_BAK_ERR;
      updSetState(&st);
      return ERR_BOOT_FLASH_WRITE;
    }
    st.state = UPD_STATE_COPYING;
    if (updSetState(&st) != true)
      return ERR_BOOT_FLASH_WRITE;
  }

  // COPYING : 앱 영역에 옮긴다. 실패하면 앱 영역이 지워져 있을 수 있다 (판정이 거른다)
  st.state       = UPD_STATE_NONE;
  st.last_result = bootCopyFirm(&st) ? UPD_RESULT_OK : UPD_RESULT_COPY_ERR;
  st.apply_ms    = millis() - pre_time;
  updSetState(&st);
  logPrintf("[%s] boot : update %s, %d ms\n", st.last_result == UPD_RESULT_OK ? "  ":"E_",
            updResultStr(st.last_result), (int)st.apply_ms);

  return st.last_result == UPD_RESULT_OK ? OK : ERR_BOOT_FLASH_WRITE;
}

// 지금 앱을 백업 슬롯에. 앱이 TAG 판정에 실패하면 백업 없이 간다 (되돌릴 수 없다, bak_size = 0)
bool bootBackupFirm(upd_state_t *p_st)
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

  if (bootCopy(FLASH_ADDR_BACKUP, FLASH_ADDR_FIRM, tag.fw_size) != true)
    return false;
  if (updCalcCrc(FLASH_ADDR_BACKUP, tag.fw_size, &crc) != true || crc != tag.fw_crc)
  {
    logPrintf("[E_] boot : backup crc error\n");
    return false;
  }

  p_st->bak_size = tag.fw_size;
  p_st->bak_crc  = tag.fw_crc;
  logPrintf("[  ] boot : backup %d B crc 0x%04X\n", (int)tag.fw_size, (unsigned)tag.fw_crc);
  return true;
}

bool bootCopyFirm(upd_state_t *p_st)
{
  uint16_t crc;


  // TAG 부터 지운다. 옮기다 꺼져도 반쯤 쓴 앱으로 점프하지 않는다
  if (flashErase(FLASH_ADDR_TAG, FLASH_SIZE_TAG) != true)
    return false;
  if (bootCopy(FLASH_ADDR_FIRM, FLASH_ADDR_UPDATE, p_st->new_size) != true)
    return false;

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

bool bootCopy(uint32_t dst_addr, uint32_t src_addr, uint32_t length)
{
  uint32_t n;


  if (flashErase(dst_addr, length) != true)
    return false;

  for (uint32_t i = 0; i < length; i += n)
  {
    n = constrain(length - i, 0, BOOT_COPY_BUF_SIZE);
    if (flashRead(src_addr + i, copy_buf, n) != true)
      return false;
    if (flashWrite(dst_addr + i, copy_buf, n) != true)
      return false;
    if ((i % (8 * BOOT_COPY_BUF_SIZE)) == 0)
      ledToggle(_DEF_LED1);
  }
  return true;
}

bool bootRead(uint32_t addr, void *p_data, uint32_t length)
{
  if (addr < FLASH_ADDR_TAG || addr + length > FLASH_ADDR_FIRM + FLASH_SIZE_FIRM)
    return false;

  memcpy(p_data, (const void *)addr, length);
  return true;
}

const char *bootImgStr(BootImgType_t img)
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
    uint16_t err_code = bootJumpFirm();   // 성공하면 돌아오지 않는다 (USB 는 bootJumpFirm 이 닫는다)
    cliPrintf("jump failed, err 0x%04X\n", err_code);
    ret = true;
  }

  if (ret == false)
  {
    cliPrintf("boot info\n");
    cliPrintf("boot jump\n");
  }
}
#endif

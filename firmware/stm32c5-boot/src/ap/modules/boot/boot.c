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
 *     ① 앱이 남긴 부팅 요청 (reset boot → 백업 레지스터 MODE_BIT_BOOT) → 머문다
 *     ② 판정 실패 → 머문다
 *     ③ 맞으면 점프. USB 를 한 번도 켜지 않았으므로 PC 에는 부트로더가 보이지 않는다
 *   머물 때만 resetCommit() 으로 리셋 원인을 기록한다. 점프할 때는 앱의 resetInit() 이 읽는다.
 *
 *   FRDM-IMXRT1186 rt1180-boot boot.c 를 내장 플래시(메모리로 바로 읽는다)에 맞게 고쳤다.
 */


#if CLI_USE(HW_BOOT)
static void cliCmd(cli_args_t *args);
#endif
static bool bootModuleInit(void);
static bool bootRead(uint32_t addr, void *p_data, uint32_t length);
static const char *bootImgStr(BootImgType_t img);

static bool is_stay = false;     // 판정에서 머물기로 했다 (그 뒤의 점프는 boot jump · FW_JUMP)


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

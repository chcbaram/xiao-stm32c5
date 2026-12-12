#include "cmd/process/cmd_boot.h"
#include "boot_cmd.h"
#include "util_core.h"


/*
 * 앱의 부트 · 업데이트 cmd (43) — 번호와 응답은 부트로더와 같다 (common/hw/include/boot_cmd.h).
 *
 *   INFO       mode APP. download.py 는 이것으로 앱인지 부트로더인지 본다
 *   VERSION    지금 앱의 TAG · firm_ver_t (부트로더의 VERSION 과 같은 모양)
 *   FW_UPDATE  응답 뒤 부팅 요청(백업 레지스터 MODE_BIT_BOOT)을 남기고 리셋 → 부트로더에 머문다 (40 5절 예비 경로)
 *   RESET      리셋
 *   그 밖      ERR_CMD_NO_CMD. FW_BEGIN ~ FW_END 는 46 에서 외부 플래시 슬롯으로 받는다
 */
#define CMD_BOOT_IMG_VER          2         // 부트로더 BootImgType_t 와 같은 값
#define CMD_BOOT_IMG_TAG          3


static uint8_t cmdBootImgType(firm_tag_t *p_tag);




bool cmdBootProcess(cmd_t *p_cmd)
{
  uint16_t cmd = p_cmd->packet.cmd;


  switch (cmd)
  {
    case BOOT_CMD_INFO:
    {
      boot_info_t info;

      memset(&info, 0, sizeof(info));
      info.magic         = MAGIC_NUMBER;
      info.mode          = HW_DEV_MODE;
      info.boot_addr     = FLASH_ADDR_BOOT;
      info.boot_size     = FLASH_SIZE_BOOT;
      info.firm_addr     = FLASH_ADDR_TAG;
      info.firm_vec_addr = FLASH_ADDR_FIRM;
      info.firm_size     = FLASH_SIZE_TAG + FLASH_SIZE_FIRM;
      info.tag_size      = FLASH_SIZE_TAG;
      info.max_fw_size   = FLASH_SIZE_FIRM;
      info.family_id     = HW_UF2_FAMILY_ID;
      info.cmd_ver       = BOOT_CMD_VER;
      snprintf(info.name,    sizeof(info.name),    "%s", _DEF_BOARD_NAME);
      snprintf(info.version, sizeof(info.version), "%s", _DEF_FIRMWATRE_VERSION);

      cmdSendResp(p_cmd, cmd, OK, (uint8_t *)&info, sizeof(info));
      break;
    }

    case BOOT_CMD_VERSION:
    {
      boot_version_t ver;
      firm_tag_t     tag;
      firm_ver_t    *p_ver = (firm_ver_t *)(FLASH_ADDR_FIRM + FLASH_SIZE_VEC);

      memset(&ver, 0, sizeof(ver));
      ver.img_type = cmdBootImgType(&tag);
      if (ver.img_type == CMD_BOOT_IMG_TAG)
      {
        ver.fw_size = tag.fw_size;
        ver.fw_crc  = tag.fw_crc;
      }
      memcpy(ver.name,    p_ver->name_str,    sizeof(ver.name) - 1);
      memcpy(ver.version, p_ver->version_str, sizeof(ver.version) - 1);

      cmdSendResp(p_cmd, cmd, OK, (uint8_t *)&ver, sizeof(ver));
      break;
    }

    case BOOT_CMD_FW_UPDATE:
      cmdSendResp(p_cmd, cmd, OK, NULL, 0);
      logPrintf("[  ] cmd : fw update -> bootloader\n");
      delay(100);                 // 응답 · 로그가 PC 로 나갈 시간
      resetToBoot();
      break;

    case BOOT_CMD_RESET:
      cmdSendResp(p_cmd, cmd, OK, NULL, 0);
      delay(100);
      resetToReset();
      break;

    default:
      cmdSendResp(p_cmd, cmd, ERR_CMD_NO_CMD, NULL, 0);
      break;
  }

  return true;
}




// 지금 도는 앱이라 이미지 CRC 는 다시 보지 않는다. TAG 가 맞는지만 본다
static uint8_t cmdBootImgType(firm_tag_t *p_tag)
{
  memcpy(p_tag, (const void *)FLASH_ADDR_TAG, sizeof(firm_tag_t));

  if (p_tag->magic_number != TAG_MAGIC_NUMBER)
    return CMD_BOOT_IMG_VER;
  if (p_tag->tag_crc != utilCalcCRC(0, (uint8_t *)p_tag, sizeof(firm_tag_t) - 4))
    return CMD_BOOT_IMG_VER;
  return CMD_BOOT_IMG_TAG;
}

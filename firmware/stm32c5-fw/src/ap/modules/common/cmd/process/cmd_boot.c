#include "common/cmd/process/cmd_boot.h"
#include "boot/boot.h"
#include "boot_cmd.h"
#include "util_core.h"


#ifdef _USE_HW_CMD


/*
 * 앱의 부트 · 업데이트 cmd (43) — 번호와 응답은 부트로더와 같다 (common/hw/include/boot_cmd.h).
 *
 *   INFO       mode APP. download.py 는 이것으로 앱인지 부트로더인지 본다
 *   VERSION    지금 앱의 TAG · firm_ver_t (부트로더의 VERSION 과 같은 모양)
 *   FW_UPDATE  응답 뒤 부팅 요청(백업 레지스터 MODE_BIT_BOOT)을 남기고 리셋 → 부트로더에 머문다 (40 5절 예비 경로)
 *   RESET      리셋. 이번에 슬롯에 받았으면 MODE_BIT_UPDATE 를 남긴다
 *   그 밖      ERR_CMD_NO_CMD
 *
 *   주 경로 (46, 40 4절) — 앱은 계속 돌고 USB 도 끊기지 않는다. 외부 플래시 슬롯(bootGetWriteSlot)에 받는다
 *     FW_BEGIN   [size][target FW] 받을 슬롯을 고른다
 *     FW_ERASE   슬롯 머리 + 크기만큼 지운다
 *     FW_WRITE   [offset][data] 슬롯 이미지 자리에. offset 은 16 B 단위 (부트로더와 같은 조각을 쓴다)
 *     FW_END     슬롯의 firm_ver_t 를 확인 → 메타 · TAG (bootCommitSlot) → [size][crc]
 *     FW_VERIFY  받은 슬롯이 맞는지
 *     RESET      → TinyUF2 → 부트로더가 MODE_BIT_UPDATE 를 보고 슬롯을 옮긴다
 */
#define CMD_BOOT_IMG_VER          2         // 부트로더 BootImgType_t 와 같은 값
#define CMD_BOOT_IMG_TAG          3
#define CMD_BOOT_WRITE_ALIGN      16        // 부트로더와 같은 조각 (쿼드워드)


static void    cmdBootInfo(cmd_t *p_cmd);
static void    cmdBootVersion(cmd_t *p_cmd);
static void    cmdBootFirmBegin(cmd_t *p_cmd);
static void    cmdBootFirmErase(cmd_t *p_cmd);
static void    cmdBootFirmWrite(cmd_t *p_cmd);
static void    cmdBootFirmEnd(cmd_t *p_cmd);
static void    cmdBootFirmVerify(cmd_t *p_cmd);
static void    cmdBootFirmUpdate(cmd_t *p_cmd);
static void    cmdBootReset(cmd_t *p_cmd);
static uint8_t cmdBootImgType(firm_tag_t *p_tag);

static int32_t  wr_length   = -1;  // 호스트가 신고한 크기. -1 이면 전송 중이 아니다
static uint32_t wr_index    = 0;   // 기록된 최대 끝 오프셋
static uint32_t wr_addr     = 0;   // 받을 슬롯의 이미지 자리
static int8_t   wr_slot     = -1;
static int8_t   staged_slot = -1;  // 이번 부팅에 받아 TAG 까지 쓴 슬롯. RESET 이 업데이트를 요청할지 본다




bool cmdBootProcess(cmd_t *p_cmd)
{
  bool ret = true;


  // 깨진 패킷(체크섬 · 길이)은 실행하지 않고 같은 명령 번호로 오류만 돌려준다
  if (p_cmd->packet.err_code != OK)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, p_cmd->packet.err_code, NULL, 0);
    return ret;
  }

  switch (p_cmd->packet.cmd)
  {
    case BOOT_CMD_INFO:
      cmdBootInfo(p_cmd);
      break;

    case BOOT_CMD_VERSION:
      cmdBootVersion(p_cmd);
      break;

    case BOOT_CMD_FW_BEGIN:
      cmdBootFirmBegin(p_cmd);
      break;

    case BOOT_CMD_FW_ERASE:
      cmdBootFirmErase(p_cmd);
      break;

    case BOOT_CMD_FW_WRITE:
      cmdBootFirmWrite(p_cmd);
      break;

    case BOOT_CMD_FW_END:
      cmdBootFirmEnd(p_cmd);
      break;

    case BOOT_CMD_FW_VERIFY:
      cmdBootFirmVerify(p_cmd);
      break;

    case BOOT_CMD_FW_UPDATE:
      cmdBootFirmUpdate(p_cmd);
      break;

    case BOOT_CMD_RESET:
      cmdBootReset(p_cmd);
      break;

    default:
      // download.py 는 FW_BEGIN 의 이 응답으로 주 경로를 모르는 옛 앱을 가린다
      cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CMD_NO_CMD, NULL, 0);
      ret = false;
      break;
  }

  return ret;
}

void cmdBootInfo(cmd_t *p_cmd)
{
  boot_info_t info;


  memset(&info, 0, sizeof(info));
  info.magic         = MAGIC_NUMBER;
  info.mode          = _DEF_DEV_MODE;
  info.boot_addr     = FLASH_ADDR_BOOT;
  info.boot_size     = FLASH_SIZE_BOOT;
  info.firm_addr     = FLASH_ADDR_TAG;
  info.firm_vec_addr = FLASH_ADDR_FIRM;
  info.firm_size     = FLASH_SIZE_TAG + FLASH_SIZE_FIRM;
  info.tag_size      = FLASH_SIZE_TAG;
  info.max_fw_size   = FLASH_SIZE_FIRM;
  info.family_id     = _DEF_UF2_FAMILY_ID;
  info.cmd_ver       = BOOT_CMD_VER;
  snprintf(info.name,    sizeof(info.name),    "%s", _DEF_BOARD_NAME);
  snprintf(info.version, sizeof(info.version), "%s", _DEF_FIRMWATRE_VERSION);

  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, (uint8_t *)&info, sizeof(info));
}

void cmdBootVersion(cmd_t *p_cmd)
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

  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, (uint8_t *)&ver, sizeof(ver));
}

void cmdBootFirmBegin(cmd_t *p_cmd)
{
  cmd_packet_t *p_packet = &p_cmd->packet;
  uint16_t      err_code = OK;
  uint32_t      size     = 0;
  uint8_t       target   = BOOT_TARGET_FW;


  if (p_packet->length < 4)
  {
    err_code = ERR_BOOT_WRONG_CMD;
  }
  else
  {
    memcpy(&size, &p_packet->data[0], 4);
    if (p_packet->length >= 5) target = p_packet->data[4];

    if (target != BOOT_TARGET_FW || size == 0 || size > FLASH_SIZE_FIRM)
      err_code = ERR_BOOT_WRONG_RANGE;
  }

  if (err_code == OK)
  {
    wr_slot = bootGetWriteSlot();
    if (wr_slot < 0)
      err_code = ERR_BOOT_NO_SLOT;
  }

  if (err_code == OK)
  {
    wr_addr     = bootGetSlotAddr((uint8_t)wr_slot) + BOOT_SLOT_HDR_SIZE;
    wr_length   = (int32_t)size;
    wr_index    = 0;
    staged_slot = -1;
    logPrintf("[  ] cmd : stage begin slot%d, %d bytes\n", wr_slot, (int)size);
  }

  cmdSendResp(p_cmd, p_packet->cmd, err_code, NULL, 0);
}

void cmdBootFirmErase(cmd_t *p_cmd)
{
  uint16_t err_code = OK;
  uint32_t pre_time;


  if (wr_length <= 0)
  {
    err_code = ERR_BOOT_WRONG_CMD;
  }
  else
  {
    pre_time = millis();
    // 슬롯 머리(TAG · 메타)부터 지운다. 받다 끊기면 TAG 가 없어 부트로더가 쓰지 않는다
    if (flashErase(wr_addr - BOOT_SLOT_HDR_SIZE, BOOT_SLOT_HDR_SIZE + (uint32_t)wr_length) != true)
      err_code = ERR_BOOT_FLASH_ERASE;
    logPrintf("[%s] cmd : stage erase %d bytes, %d ms\n", err_code == OK ? "  ":"E_", (int)wr_length, (int)(millis() - pre_time));
  }

  cmdSendResp(p_cmd, p_cmd->packet.cmd, err_code, NULL, 0);
}

void cmdBootFirmWrite(cmd_t *p_cmd)
{
  cmd_packet_t *p_packet = &p_cmd->packet;
  uint16_t      err_code = OK;
  uint32_t      offset   = 0;
  uint32_t      n        = 0;


  if (p_packet->length < 4 || wr_length <= 0)
  {
    err_code = ERR_BOOT_WRONG_CMD;
  }
  else
  {
    n = p_packet->length - 4;
    memcpy(&offset, &p_packet->data[0], 4);

    if ((offset % CMD_BOOT_WRITE_ALIGN) != 0 || n == 0)
      err_code = ERR_BOOT_WRONG_RANGE;
    else if (offset > (uint32_t)wr_length || n > (uint32_t)wr_length - offset)
      err_code = ERR_BOOT_WRONG_RANGE;
    else if (flashWrite(wr_addr + offset, &p_packet->data[4], n) != true)
      err_code = ERR_BOOT_FLASH_WRITE;
    else if ((offset + n) > wr_index)
      wr_index = offset + n;
  }

  cmdSendResp(p_cmd, p_packet->cmd, err_code, NULL, 0);
}

void cmdBootFirmEnd(cmd_t *p_cmd)
{
  uint16_t   err_code = OK;
  uint32_t   resp[2]  = {0, 0};
  firm_ver_t ver;
  uint16_t   crc      = 0;
  uint32_t   pre_time = millis();


  // 크기는 슬롯 안 firm_ver_t.firm_size (부트로더 FW_END 와 같다)
  if (wr_length <= 0 || wr_index == 0)
    err_code = ERR_BOOT_WRONG_CMD;
  else if (flashRead(wr_addr + FLASH_SIZE_VEC, (uint8_t *)&ver, sizeof(ver)) != true)
    err_code = ERR_BOOT_FLASH_READ;
  else if (ver.magic_number != VERSION_MAGIC_NUMBER || ver.firm_addr != FLASH_ADDR_FIRM)
    err_code = ERR_BOOT_INVALID_FW;
  else if (ver.firm_size == 0 || ver.firm_size > wr_index)
    err_code = ERR_BOOT_TAG_SIZE;
  else
    err_code = bootCommitSlot((uint8_t)wr_slot, ver.firm_size, &crc);

  if (err_code == OK)
  {
    staged_slot = wr_slot;
    resp[0]     = ver.firm_size;
    resp[1]     = crc;
    logPrintf("[  ] cmd : stage end %d bytes, crc 0x%04X (%d ms)\n", (int)ver.firm_size, crc, (int)(millis() - pre_time));
    cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, (uint8_t *)resp, sizeof(resp));
  }
  else
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, err_code, NULL, 0);
  }

  wr_length = -1;
}

void cmdBootFirmVerify(cmd_t *p_cmd)
{
  uint16_t         err_code = OK;
  boot_slot_info_t info;


  if (staged_slot < 0)
    err_code = ERR_BOOT_INVALID_FW;
  else if (bootGetSlotInfo((uint8_t)staged_slot, &info) != true)
    err_code = ERR_BOOT_FW_CRC;

  cmdSendResp(p_cmd, p_cmd->packet.cmd, err_code, NULL, 0);
}

void cmdBootFirmUpdate(cmd_t *p_cmd)
{
  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, NULL, 0);
  logPrintf("[  ] cmd : fw update -> bootloader\n");
  delay(100);                 // 응답 · 로그가 PC 로 나갈 시간
  resetToBoot();
}

void cmdBootReset(cmd_t *p_cmd)
{
  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, NULL, 0);
  delay(100);

  // 받은 직후에만 요청한다. 앱 seq 를 모르면(UF2 로 쓴 앱) 옛 슬롯도 새것으로 보이기 때문이다
  if (staged_slot >= 0)
    resetToUpdate();
  else
    resetToReset();
}

// 지금 도는 앱이라 이미지 CRC 는 다시 보지 않는다. TAG 가 맞는지만 본다
uint8_t cmdBootImgType(firm_tag_t *p_tag)
{
  memcpy(p_tag, (const void *)FLASH_ADDR_TAG, sizeof(firm_tag_t));

  if (p_tag->magic_number != TAG_MAGIC_NUMBER)
    return CMD_BOOT_IMG_VER;
  if (p_tag->tag_crc != utilCalcCRC(0, (uint8_t *)p_tag, sizeof(firm_tag_t) - 4))
    return CMD_BOOT_IMG_VER;
  return CMD_BOOT_IMG_TAG;
}

#endif

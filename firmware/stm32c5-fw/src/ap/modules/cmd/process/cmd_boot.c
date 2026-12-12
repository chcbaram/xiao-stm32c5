#include "cmd/process/cmd_boot.h"
#include "boot_cmd.h"
#include "util_core.h"


/*
 * 앱의 부트 · 업데이트 cmd (43) — 번호와 응답은 부트로더와 같다 (common/hw/include/boot_cmd.h).
 *
 *   INFO       mode APP. download.py 는 이것으로 앱인지 부트로더인지 본다
 *   VERSION    지금 앱의 TAG · firm_ver_t (부트로더의 VERSION 과 같은 모양)
 *   FW_UPDATE  응답 뒤 부팅 요청(백업 레지스터 MODE_BIT_BOOT)을 남기고 리셋 → 부트로더에 머문다 (40 5절 예비 경로)
 *   RESET      리셋. 상태가 READY 면 부트로더가 새 이미지를 옮긴다
 *   그 밖      ERR_CMD_NO_CMD
 *
 *   주 경로 (46, 40 5절) — 앱은 계속 돌고 USB 도 끊기지 않는다. 외부 플래시 새 이미지 슬롯(QSPI_ADDR_NEW)에 받는다
 *     FW_BEGIN   [size][target FW] 상태 RECEIVING
 *     FW_ERASE   슬롯을 크기만큼 지운다
 *     FW_WRITE   [offset][data] 슬롯에. offset 은 16 B 단위 (부트로더와 같은 조각을 쓴다)
 *     FW_END     슬롯의 firm_ver_t · CRC 를 확인 → 상태 READY → [size][crc]
 *     FW_VERIFY  상태가 READY 이고 슬롯 CRC 가 맞는지
 *     RESET      → TinyUF2 → 부트로더가 READY 를 보고 백업 · 옮기기
 */
#define CMD_BOOT_IMG_VER          2         // 부트로더 BootImgType_t 와 같은 값
#define CMD_BOOT_IMG_TAG          3
#define CMD_BOOT_WRITE_ALIGN      16    // 부트로더와 같은 조각 (쿼드워드)


static uint8_t  cmdBootImgType(firm_tag_t *p_tag);
static uint16_t cmdBootBegin(uint8_t *p_data, uint32_t length);
static uint16_t cmdBootErase(void);
static uint16_t cmdBootWrite(uint8_t *p_data, uint32_t length);
static uint16_t cmdBootEnd(uint32_t *p_size, uint32_t *p_crc);
static uint16_t cmdBootVerify(void);

static int32_t  wr_length = -1;    // 호스트가 신고한 크기. -1 이면 전송 중이 아니다
static uint32_t wr_index  = 0;     // 기록된 최대 끝 오프셋




bool cmdBootProcess(cmd_t *p_cmd)
{
  uint16_t  cmd      = p_cmd->packet.cmd;
  uint16_t  err_code = OK;
  uint8_t  *p_data   = p_cmd->packet.data;
  uint32_t  length   = p_cmd->packet.length;


  // 깨진 패킷(체크섬 · 길이)은 실행하지 않고 같은 명령 번호로 오류만 돌려준다
  if (p_cmd->packet.err_code != OK)
  {
    cmdSendResp(p_cmd, cmd, p_cmd->packet.err_code, NULL, 0);
    return true;
  }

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

    case BOOT_CMD_FW_BEGIN:
      err_code = cmdBootBegin(p_data, length);
      cmdSendResp(p_cmd, cmd, err_code, NULL, 0);
      break;

    case BOOT_CMD_FW_ERASE:
      err_code = cmdBootErase();
      cmdSendResp(p_cmd, cmd, err_code, NULL, 0);
      break;

    case BOOT_CMD_FW_WRITE:
      err_code = cmdBootWrite(p_data, length);
      cmdSendResp(p_cmd, cmd, err_code, NULL, 0);
      break;

    case BOOT_CMD_FW_END:
    {
      uint32_t resp[2] = {0, 0};

      err_code  = cmdBootEnd(&resp[0], &resp[1]);
      wr_length = -1;

      if (err_code == OK)
        cmdSendResp(p_cmd, cmd, OK, (uint8_t *)resp, sizeof(resp));
      else
        cmdSendResp(p_cmd, cmd, err_code, NULL, 0);
      break;
    }

    case BOOT_CMD_FW_VERIFY:
      err_code = cmdBootVerify();
      cmdSendResp(p_cmd, cmd, err_code, NULL, 0);
      break;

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
uint8_t cmdBootImgType(firm_tag_t *p_tag)
{
  memcpy(p_tag, (const void *)FLASH_ADDR_TAG, sizeof(firm_tag_t));

  if (p_tag->magic_number != TAG_MAGIC_NUMBER)
    return CMD_BOOT_IMG_VER;
  if (p_tag->tag_crc != utilCalcCRC(0, (uint8_t *)p_tag, sizeof(firm_tag_t) - 4))
    return CMD_BOOT_IMG_VER;
  return CMD_BOOT_IMG_TAG;
}

uint16_t cmdBootBegin(uint8_t *p_data, uint32_t length)
{
  upd_state_t st;
  uint32_t    size   = 0;
  uint8_t     target = BOOT_TARGET_FW;


  if (length < 4 || updGetState(&st) != true)
    return ERR_BOOT_WRONG_CMD;

  memcpy(&size, &p_data[0], 4);
  if (length >= 5) target = p_data[4];

  if (target != BOOT_TARGET_FW)
    return ERR_BOOT_WRONG_RANGE;
  if (size == 0 || size > FLASH_SIZE_FIRM || size > QSPI_SIZE_SLOT)
    return ERR_BOOT_WRONG_RANGE;

  // 받는 중에 리셋되어도 부트로더가 반쯤 받은 슬롯을 쓰지 않게 먼저 남긴다
  st.state    = UPD_STATE_RECEIVING;
  st.new_size = 0;
  st.new_crc  = 0;
  memset(st.new_version, 0, sizeof(st.new_version));
  if (updSetState(&st) != true)
    return ERR_BOOT_FLASH_WRITE;

  wr_length = (int32_t)size;
  wr_index  = 0;
  logPrintf("[  ] cmd : stage begin %d bytes\n", (int)size);
  return OK;
}

uint16_t cmdBootErase(void)
{
  uint32_t pre_time;
  bool     ret;


  if (wr_length <= 0)
    return ERR_BOOT_WRONG_CMD;

  pre_time = millis();
  ret      = qspiErase(QSPI_ADDR_NEW, (uint32_t)wr_length);
  logPrintf("[%s] cmd : stage erase %d bytes, %d ms\n", ret ? "  ":"E_", (int)wr_length, (int)(millis() - pre_time));

  return ret ? OK : ERR_BOOT_FLASH_ERASE;
}

uint16_t cmdBootWrite(uint8_t *p_data, uint32_t length)
{
  uint32_t offset = 0;
  uint32_t n;


  if (length < 4 || wr_length <= 0)
    return ERR_BOOT_WRONG_CMD;

  n = length - 4;
  memcpy(&offset, &p_data[0], 4);

  if ((offset % CMD_BOOT_WRITE_ALIGN) != 0 || n == 0)
    return ERR_BOOT_WRONG_RANGE;
  if (offset > (uint32_t)wr_length || n > (uint32_t)wr_length - offset)
    return ERR_BOOT_WRONG_RANGE;

  if (qspiWrite(QSPI_ADDR_NEW + offset, &p_data[4], n) != true)
    return ERR_BOOT_FLASH_WRITE;

  if ((offset + n) > wr_index)
    wr_index = offset + n;

  return OK;
}

uint16_t cmdBootEnd(uint32_t *p_size, uint32_t *p_crc)
{
  upd_state_t st;
  firm_ver_t  ver;
  uint16_t    crc;
  uint32_t    pre_time;


  if (wr_length <= 0 || wr_index == 0 || updGetState(&st) != true)
    return ERR_BOOT_WRONG_CMD;

  // 크기는 슬롯 안 firm_ver_t.firm_size (부트로더 FW_END 와 같다)
  if (qspiRead(QSPI_ADDR_NEW + FLASH_SIZE_VEC, (uint8_t *)&ver, sizeof(ver)) != true)
    return ERR_BOOT_FLASH_READ;
  if (ver.magic_number != VERSION_MAGIC_NUMBER || ver.firm_addr != FLASH_ADDR_FIRM)
    return ERR_BOOT_INVALID_FW;
  if (ver.firm_size == 0 || ver.firm_size > wr_index)
    return ERR_BOOT_TAG_SIZE;

  pre_time = millis();
  if (updSlotCrc(QSPI_ADDR_NEW, ver.firm_size, &crc) != true)
    return ERR_BOOT_FLASH_READ;

  st.state       = UPD_STATE_READY;
  st.new_size    = ver.firm_size;
  st.new_crc     = crc;
  st.last_result = UPD_RESULT_NONE;
  memcpy(st.new_version, ver.version_str, sizeof(st.new_version));
  if (updSetState(&st) != true)
    return ERR_BOOT_FLASH_WRITE;

  *p_size = ver.firm_size;
  *p_crc  = crc;
  logPrintf("[  ] cmd : stage end %d bytes, crc 0x%04X (%d ms) -> READY\n", (int)ver.firm_size, crc, (int)(millis() - pre_time));
  return OK;
}

uint16_t cmdBootVerify(void)
{
  upd_state_t st;
  uint16_t    crc;


  if (updGetState(&st) != true || st.state != UPD_STATE_READY)
    return ERR_BOOT_INVALID_FW;
  if (updSlotCrc(QSPI_ADDR_NEW, st.new_size, &crc) != true)
    return ERR_BOOT_FLASH_READ;
  if (crc != st.new_crc)
    return ERR_BOOT_FW_CRC;
  return OK;
}

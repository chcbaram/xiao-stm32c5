#include "cmd/process/cmd_boot.h"
#include "boot/boot.h"
#include "boot_cmd.h"
#include "util_core.h"


#ifdef _USE_HW_CMD


/*
 * 부트로더 cmd 셋 (43, 40 5절 예비 경로) — FRDM-IMXRT1186 cmd_boot.c 를 내장 플래시에 맞췄다.
 * 명령 번호 · 응답은 common/hw/include/boot_cmd.h (앱과 같은 파일).
 *
 *   쓰는 순서 (전원이 끊겨도 부트로더가 머물 수 있게)
 *     FW_BEGIN  TAG 페이지(0x0801_8000)를 먼저 지운다 → 옛 앱은 이제 판정에서 빠진다
 *     FW_ERASE  앱 영역(0x0801_A000 ~)을 크기만큼 페이지(8 KB) 단위로 지운다
 *     FW_WRITE  앱 영역에 [offset][data]. offset 은 16 바이트(쿼드워드) 단위 — 한 쿼드워드를 두 번 쓰지 않게
 *     FW_END    CRC-16 을 계산해 TAG 를 쓴다 (커밋). [size][crc] 를 돌려주면 PC 가 자기 계산과 비교한다
 *     FW_JUMP   판정이 TAG 면 USB 를 떼고 앱으로 점프
 *
 *   대상은 FW 만 받는다. BOOT 는 읽기만 (부트로더는 UF2 로만 고친다), DATA 는 없다 (46 에서 외부 플래시).
 *   주소 거부는 flash 드라이버도 한다 (TinyUF2 · 부트로더 영역).
 *
 *   뱅크 1 에서 돌며 뱅크 1 페이지를 지우면 CPU 가 페이지마다 약 2.2 ms 멈춘다 (25).
 *   그동안 USB 는 NAK 로 버티고 PC 는 기다린다.
 */
#define BOOT_READ_MAX             512
#define BOOT_WRITE_ALIGN          16
#define BOOT_WRITE_ADDR           FLASH_ADDR_FIRM


static void cmdBootInfo(cmd_t *p_cmd);
static void cmdBootVersion(cmd_t *p_cmd);
static void cmdBootFwBegin(cmd_t *p_cmd);
static void cmdBootFwErase(cmd_t *p_cmd);
static void cmdBootFwWrite(cmd_t *p_cmd);
static void cmdBootFwRead(cmd_t *p_cmd);
static void cmdBootFwEnd(cmd_t *p_cmd);
static void cmdBootFwVerify(cmd_t *p_cmd);
static void cmdBootFwJump(cmd_t *p_cmd);
static void cmdBootReset(cmd_t *p_cmd);

//-- FW_BEGIN ~ FW_END 사이의 전송 상태
static int32_t  wr_length = -1;    // 호스트가 신고한 크기. -1 이면 전송 중이 아니다
static uint32_t wr_index  = 0;     // 기록된 최대 끝 오프셋

static uint8_t  buf[BOOT_READ_MAX];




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
      cmdBootFwBegin(p_cmd);
      break;

    case BOOT_CMD_FW_ERASE:
      cmdBootFwErase(p_cmd);
      break;

    case BOOT_CMD_FW_WRITE:
      cmdBootFwWrite(p_cmd);
      break;

    case BOOT_CMD_FW_READ:
      cmdBootFwRead(p_cmd);
      break;

    case BOOT_CMD_FW_END:
      cmdBootFwEnd(p_cmd);
      break;

    case BOOT_CMD_FW_VERIFY:
      cmdBootFwVerify(p_cmd);
      break;

    case BOOT_CMD_FW_UPDATE:
    case BOOT_CMD_FW_JUMP:
      cmdBootFwJump(p_cmd);
      break;

    case BOOT_CMD_RESET:
      cmdBootReset(p_cmd);
      break;

    default:
      // BAUD 도 여기로 온다. USB CDC 라 보율이 없다
      cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_BOOT_WRONG_CMD, NULL, 0);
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
  firm_ver_t     fw_ver;
  firm_tag_t     tag;


  memset(&ver, 0, sizeof(ver));
  ver.img_type = (uint8_t)bootVerifyFirm();

  if (bootGetTag(&tag))
  {
    ver.fw_size = tag.fw_size;
    ver.fw_crc  = tag.fw_crc;
  }
  if (bootGetVer(&fw_ver))
  {
    memcpy(ver.name,    fw_ver.name_str,    sizeof(ver.name));
    memcpy(ver.version, fw_ver.version_str, sizeof(ver.version));
  }
  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, (uint8_t *)&ver, sizeof(ver));
}

void cmdBootFwBegin(cmd_t *p_cmd)
{
  cmd_packet_t *p_packet = &p_cmd->packet;
  uint16_t      err_code = OK;
  upd_state_t   st;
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

    // BOOT : 부트로더는 UF2 로만 고친다 (쓰다 끊기면 부팅할 것이 없다). DATA : 없다
    if (target != BOOT_TARGET_FW || size == 0 || size > FLASH_SIZE_FIRM)
      err_code = ERR_BOOT_WRONG_RANGE;
  }

  if (err_code == OK)
  {
    // 외부 플래시에 받아 둔 새 이미지가 있으면 버린다. 직접 받은 앱을 다음 부팅에 덮어쓰지 않게 (46)
    if (updGetState(&st) == true && st.state != UPD_STATE_NONE)
    {
      st.state = UPD_STATE_NONE;
      updSetState(&st);
    }

    // TAG 를 먼저 지운다. 전송이 중간에 끊겨도 TAG 가 없어 옛(반쯤 덮인) 앱을 실행하지 않는다
    if (flashErase(FLASH_ADDR_TAG, FLASH_SIZE_TAG) != true)
      err_code = ERR_BOOT_FLASH_ERASE;
  }

  if (err_code == OK)
  {
    wr_length = (int32_t)size;
    wr_index  = 0;
    logPrintf("[  ] cmd : fw begin %d bytes\n", (int)size);
  }

  cmdSendResp(p_cmd, p_packet->cmd, err_code, NULL, 0);
}

void cmdBootFwErase(cmd_t *p_cmd)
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
    if (flashErase(BOOT_WRITE_ADDR, (uint32_t)wr_length) != true)   // 드라이버가 페이지 단위로 넓힌다
      err_code = ERR_BOOT_FLASH_ERASE;
    logPrintf("[%s] cmd : fw erase %d bytes, %d ms\n", err_code == OK ? "  ":"E_", (int)wr_length, (int)(millis() - pre_time));
  }

  cmdSendResp(p_cmd, p_cmd->packet.cmd, err_code, NULL, 0);
}

void cmdBootFwWrite(cmd_t *p_cmd)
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

    // 내장 플래시는 쿼드워드(16 B)를 한 번만 쓸 수 있다 (ECC). 조각의 시작을 맞춰 겹쳐 쓰지 않게 한다
    if ((offset % BOOT_WRITE_ALIGN) != 0 || n == 0)
      err_code = ERR_BOOT_WRONG_RANGE;
    else if (offset > (uint32_t)wr_length || n > (uint32_t)wr_length - offset)
      err_code = ERR_BOOT_WRONG_RANGE;
    else if (flashWrite(BOOT_WRITE_ADDR + offset, &p_packet->data[4], n) != true)
      err_code = ERR_BOOT_FLASH_WRITE;
    else if ((offset + n) > wr_index)
      wr_index = offset + n;
  }

  cmdSendResp(p_cmd, p_packet->cmd, err_code, NULL, 0);
}

void cmdBootFwRead(cmd_t *p_cmd)
{
  cmd_packet_t *p_packet = &p_cmd->packet;
  uint16_t      err_code = OK;
  uint32_t      offset   = 0;
  uint32_t      len      = 0;
  uint8_t       target   = BOOT_TARGET_FW;
  uint32_t      base     = FLASH_ADDR_TAG;               // FW 는 TAG 부터 (FRDM 과 같다)
  uint32_t      size     = FLASH_SIZE_TAG + FLASH_SIZE_FIRM;


  if (p_packet->length < 8)
  {
    err_code = ERR_BOOT_WRONG_CMD;
  }
  else
  {
    memcpy(&offset, &p_packet->data[0], 4);
    memcpy(&len,    &p_packet->data[4], 4);
    if (p_packet->length >= 9) target = p_packet->data[8];

    if (target == BOOT_TARGET_BOOT) { base = FLASH_ADDR_BOOT; size = FLASH_SIZE_BOOT; }

    if (target > BOOT_TARGET_BOOT || len > BOOT_READ_MAX || offset > size || len > size - offset)
      err_code = ERR_BOOT_WRONG_RANGE;
    else if (flashRead(base + offset, buf, len) != true)
      err_code = ERR_BOOT_FLASH_READ;
  }

  if (err_code == OK)
    cmdSendResp(p_cmd, p_packet->cmd, OK, buf, len);
  else
    cmdSendResp(p_cmd, p_packet->cmd, err_code, NULL, 0);
}

void cmdBootFwEnd(cmd_t *p_cmd)
{
  /*
   * TAG 를 마지막에 쓴다. 이게 커밋 마커다.
   *
   * 크기는 firm_ver_t.firm_size 를 쓴다 (mkfwtag.py 와 같다). PC 가 덧붙인 바이트가 있어도
   * 판정(bootVerifyFirm: firm_size == fw_size)과 어긋나지 않게.
   */
  uint16_t   err_code = OK;
  uint32_t   resp[2]  = {0, 0};
  firm_ver_t ver;
  uint16_t   crc;


  if (wr_length <= 0 || wr_index == 0)
    err_code = ERR_BOOT_WRONG_CMD;
  else if (bootGetVer(&ver) != true || ver.firm_addr != FLASH_ADDR_FIRM)
    err_code = ERR_BOOT_INVALID_FW;
  else if (ver.firm_size == 0 || ver.firm_size > wr_index)
    err_code = ERR_BOOT_TAG_SIZE;
  else if (bootWriteTag(ver.firm_size, &crc) != true)   // BEGIN 에서 지웠지만 END 가 두 번 올 수도 있어 다시 지우고 쓴다
    err_code = ERR_BOOT_FLASH_WRITE;

  if (err_code == OK)
  {
    resp[0] = ver.firm_size;
    resp[1] = crc;
    logPrintf("[  ] cmd : fw end %d bytes (rx %d), crc 0x%04X\n", (int)ver.firm_size, (int)wr_index, crc);
    cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, (uint8_t *)resp, sizeof(resp));
  }
  else
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, err_code, NULL, 0);
  }

  wr_length = -1;
}

void cmdBootFwVerify(cmd_t *p_cmd)
{
  uint16_t err_code = OK;
  uint8_t  img      = (uint8_t)bootVerifyFirm();


  if (img != BOOT_IMG_TAG)
    err_code = ERR_BOOT_INVALID_FW;

  cmdSendResp(p_cmd, p_cmd->packet.cmd, err_code, &img, 1);
}

// FW_UPDATE · FW_JUMP : 부트로더에서는 앱으로 점프한다. 앱이 없으면 점프하지 않고 오류를 돌려준다
void cmdBootFwJump(cmd_t *p_cmd)
{
  if (bootVerifyFirm() != BOOT_IMG_TAG)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_BOOT_INVALID_FW, NULL, 0);
    return;
  }

  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, NULL, 0);
  logPrintf("[  ] cmd : jump\n");
  delay(50);              // 응답이 PC 로 나갈 시간
  bootJumpFirm();         // USB 는 bootJumpFirm 이 닫는다. 위에서 검사했으므로 돌아오지 않는다
}

void cmdBootReset(cmd_t *p_cmd)
{
  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, NULL, 0);
  delay(50);
  resetToReset();
}

#endif

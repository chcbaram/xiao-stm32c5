#include "common/cmd/process/cmd_dev.h"
#include "common/dev/dev.h"


#ifdef _USE_HW_CMD


/*
 * 장치 공통 cmd (63, 61 4 · 5절) — cmd → dev 한 방향
 *
 *   DEV_INFO   dev_info_t 그대로 (88 B)
 *   MOD_LIST   [u8 start] → [u8 count] + 항목 × count (항목 26 B). start 가 끝을 넘으면 count 0
 *   그 밖      false — cmd_boot 이 받아 ERR_CMD_NO_CMD (download.py 의 옛 앱 판별이 그대로)
 */
#define CMD_DEV_MOD_ENTRY_SIZE 26


static void cmdDevInfo(cmd_t *p_cmd);
static void cmdDevModList(cmd_t *p_cmd);

static uint8_t resp_buf[1 + DEV_MOD_MAX * CMD_DEV_MOD_ENTRY_SIZE]; // cmd 스레드 스택에 두지 않는다




bool cmdDevProcess(cmd_t *p_cmd)
{
  // 깨진 패킷은 cmd_boot 이 같은 번호로 오류를 돌려준다
  if (p_cmd->packet.err_code != OK)
    return false;

  switch (p_cmd->packet.cmd)
  {
    case DEV_CMD_INFO:
      cmdDevInfo(p_cmd);
      return true;

    case DEV_CMD_MOD_LIST:
      cmdDevModList(p_cmd);
      return true;

    default:
      return false;
  }
}

void cmdDevInfo(cmd_t *p_cmd)
{
  dev_info_t info;


  devGetInfo(&info);
  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, (uint8_t *)&info, sizeof(info));
}

void cmdDevModList(cmd_t *p_cmd)
{
  uint8_t  start = 0;
  uint8_t  count = 0;
  uint32_t len   = 1;


  if (p_cmd->packet.length >= 1)
    start = p_cmd->packet.data[0];

  for (uint8_t i = start; i < devGetModCount() && len + CMD_DEV_MOD_ENTRY_SIZE <= sizeof(resp_buf); i++)
  {
    const dev_mod_t *p_mod = devGetMod(i);
    uint8_t         *p     = &resp_buf[len];

    p[0] = i;
    p[1] = p_mod->kind & 0xFF;
    p[2] = p_mod->kind >> 8;
    p[3] = p_mod->inst;
    p[4] = p_mod->ver;
    p[5] = p_mod->flags;
    memcpy(&p[6], p_mod->name, DEV_MOD_NAME_LEN);
    memcpy(&p[22], p_mod->pins, DEV_MOD_PIN_MAX);

    len += CMD_DEV_MOD_ENTRY_SIZE;
    count++;
  }
  resp_buf[0] = count;

  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, resp_buf, len);
}

#endif

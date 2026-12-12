#include "common/cmd/process/cmd_dev.h"
#include "common/dev/dev.h"


#ifdef _USE_HW_CMD


/*
 * 장치 공통 cmd (63, 61 4 · 5절) — cmd → dev 한 방향
 *
 *   DEV_INFO   dev_info_t 그대로 (88 B)
 *   MOD_LIST   [u8 start] → [u8 count] + 항목 × count (항목 26 B). start 가 끝을 넘으면 count 0
 *   STREAM_DESC  [u8 id] → id · mod_idx · ch_count · sample_type · rate_hz f32 · 채널 × 28 B (64)
 *   STREAM_START · STOP  [u8 id] → DATA 없음. 없는 id 는 ERR_STREAM_ID
 *   그 밖      false — cmd_boot 이 받아 ERR_CMD_NO_CMD (download.py 의 옛 앱 판별이 그대로)
 */
#define CMD_DEV_MOD_ENTRY_SIZE 26
#define CMD_DEV_CH_SIZE        (DEV_CH_NAME_LEN + DEV_CH_UNIT_LEN + 4 + 4)
#define CMD_DEV_DESC_SIZE      (8 + DEV_CH_MAX * CMD_DEV_CH_SIZE)


static void cmdDevInfo(cmd_t *p_cmd);
static void cmdDevModList(cmd_t *p_cmd);
static void cmdDevStreamDesc(cmd_t *p_cmd);
static void cmdDevStreamOnOff(cmd_t *p_cmd);

// cmd 스레드 스택에 두지 않는다
static uint8_t resp_buf[CMD_DEV_DESC_SIZE > 1 + DEV_MOD_MAX *CMD_DEV_MOD_ENTRY_SIZE
                        ? CMD_DEV_DESC_SIZE
                        : 1 + DEV_MOD_MAX * CMD_DEV_MOD_ENTRY_SIZE];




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

    case DEV_CMD_STREAM_DESC:
      cmdDevStreamDesc(p_cmd);
      return true;

    case DEV_CMD_STREAM_START:
    case DEV_CMD_STREAM_STOP:
      cmdDevStreamOnOff(p_cmd);
      return true;

    default:
      return false;
  }
}

void cmdDevUpdate(cmd_t *p_cmd, bool is_connected)
{
  const uint8_t *p_data;
  uint32_t       len;


  if (is_connected != true)
  {
    devStreamStopAll();
    return;
  }

  for (uint8_t id = 0; id < devGetStreamCount(); id++)
  {
    p_data = devStreamTxGet(id, &len);
    if (p_data != NULL)
      devStreamTxDone(id, cmdSend(p_cmd, PKT_TYPE_STREAM, id, OK, (uint8_t *)p_data, len));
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

void cmdDevStreamDesc(cmd_t *p_cmd)
{
  const dev_stream_t *p_stream = NULL;
  uint32_t            len      = 8;


  if (p_cmd->packet.length >= 1)
    p_stream = devGetStream(p_cmd->packet.data[0]);
  if (p_stream == NULL)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_STREAM_ID, NULL, 0);
    return;
  }

  resp_buf[0] = p_stream->id;
  resp_buf[1] = p_stream->mod_idx;
  resp_buf[2] = p_stream->ch_count;
  resp_buf[3] = p_stream->sample_type;
  memcpy(&resp_buf[4], &p_stream->rate_hz, 4);
  for (uint8_t i = 0; i < p_stream->ch_count; i++)
  {
    const dev_ch_t *p_ch = &p_stream->p_ch[i];
    uint8_t        *p    = &resp_buf[len];

    memcpy(&p[0], p_ch->name, DEV_CH_NAME_LEN);
    memcpy(&p[DEV_CH_NAME_LEN], p_ch->unit, DEV_CH_UNIT_LEN);
    memcpy(&p[DEV_CH_NAME_LEN + DEV_CH_UNIT_LEN], &p_ch->scale, 4);
    memcpy(&p[DEV_CH_NAME_LEN + DEV_CH_UNIT_LEN + 4], &p_ch->offset, 4);
    len += CMD_DEV_CH_SIZE;
  }

  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, resp_buf, len);
}

void cmdDevStreamOnOff(cmd_t *p_cmd)
{
  bool ret = false;


  if (p_cmd->packet.length >= 1)
  {
    if (p_cmd->packet.cmd == DEV_CMD_STREAM_START)
      ret = devStreamStart(p_cmd->packet.data[0]);
    else
      ret = devStreamStop(p_cmd->packet.data[0]);
  }
  cmdSendResp(p_cmd, p_cmd->packet.cmd, ret ? OK : ERR_STREAM_ID, NULL, 0);
}

#endif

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
 *   PARAM_DESC [u16 id] → 42 B + 선택지(0 으로 끝) (61 6절)
 *   PARAM_GET  [u16 id] → u16 id + 값 8 B. PARAM_SET [u16 id + 값 8 B] → 들어간 값.
 *              없는 id ERR_PARAM_ID, 읽기 전용 ERR_PARAM_RO, set 이 거절하면 ERR_PARAM_RANGE
 *   그 밖      모듈 process 콜백 (HAS_CMD, 66b — CAN 0x03xx). 아무도 맡지 않으면 false — cmd_boot 이 받아
 *              ERR_CMD_NO_CMD (download.py 의 옛 앱 판별이 그대로)
 *   cmdDevAttach  채널을 연 뒤 한 번 모듈 attach 콜백 (자기 스레드에서 보내는 모듈, CAN)
 *   cmdDevUpdate  매 바퀴 모듈 update 콜백, 그다음 찬 스트림 묶음
 */
#define CMD_DEV_MOD_ENTRY_SIZE 26
#define CMD_DEV_CH_SIZE        (DEV_CH_NAME_LEN + DEV_CH_UNIT_LEN + 4 + 4)
#define CMD_DEV_DESC_SIZE      (8 + DEV_CH_MAX * CMD_DEV_CH_SIZE)


static void cmdDevInfo(cmd_t *p_cmd);
static void cmdDevModList(cmd_t *p_cmd);
static void cmdDevStreamDesc(cmd_t *p_cmd);
static void cmdDevStreamOnOff(cmd_t *p_cmd);
static void cmdDevParamDesc(cmd_t *p_cmd);
static void cmdDevParamGetSet(cmd_t *p_cmd);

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

    case DEV_CMD_PARAM_DESC:
      cmdDevParamDesc(p_cmd);
      return true;

    case DEV_CMD_PARAM_GET:
    case DEV_CMD_PARAM_SET:
      cmdDevParamGetSet(p_cmd);
      return true;

    default:
      break;
  }

  // 모듈 명령 (HAS_CMD): 맡는 모듈이 응답한다
  for (uint8_t i = 0; i < devGetModCount(); i++)
  {
    const dev_mod_t *p_mod = devGetMod(i);

    if (p_mod->process != NULL && p_mod->process(p_cmd) == true)
      return true;
  }
  return false;
}

void cmdDevAttach(cmd_driver_t *p_driver)
{
  for (uint8_t i = 0; i < devGetModCount(); i++)
  {
    const dev_mod_t *p_mod = devGetMod(i);

    if (p_mod->attach != NULL)
      p_mod->attach(p_driver);
  }
}

void cmdDevUpdate(cmd_t *p_cmd, bool is_connected)
{
  const uint8_t *p_data;
  uint32_t       len;


  for (uint8_t i = 0; i < devGetModCount(); i++)
  {
    const dev_mod_t *p_mod = devGetMod(i);

    if (p_mod->update != NULL)
      p_mod->update(p_cmd, is_connected);
  }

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

void cmdDevParamDesc(cmd_t *p_cmd)
{
  const dev_param_t *p_param = NULL;
  uint8_t            mod_idx = 0;
  uint16_t           id      = 0;
  uint32_t           len     = 42;


  if (p_cmd->packet.length >= 2)
  {
    id      = p_cmd->packet.data[0] | (p_cmd->packet.data[1] << 8);
    p_param = devGetParam(id, &mod_idx);
  }
  if (p_param == NULL)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_PARAM_ID, NULL, 0);
    return;
  }

  memset(resp_buf, 0, len);
  resp_buf[0] = id & 0xFF;
  resp_buf[1] = id >> 8;
  resp_buf[2] = mod_idx;
  resp_buf[3] = p_param->type;
  resp_buf[4] = p_param->flags;
  resp_buf[5] = p_param->widget;
  strncpy((char *)&resp_buf[6], p_param->name, DEV_PARAM_NAME_LEN);
  if (p_param->unit != NULL)
    strncpy((char *)&resp_buf[22], p_param->unit, DEV_PARAM_UNIT_LEN);
  memcpy(&resp_buf[30], &p_param->min, 4);
  memcpy(&resp_buf[34], &p_param->max, 4);
  memcpy(&resp_buf[38], &p_param->step, 4);
  if (p_param->labels != NULL)
  {
    uint32_t n = strnlen(p_param->labels, sizeof(resp_buf) - len - 1);

    memcpy(&resp_buf[len], p_param->labels, n);
    len += n;
  }
  resp_buf[len++] = 0;

  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, resp_buf, len);
}

void cmdDevParamGetSet(cmd_t *p_cmd)
{
  const dev_param_t *p_param = NULL;
  dev_value_t        value   = {0};
  uint16_t           id      = 0;
  uint16_t           err     = OK;
  bool               is_set  = p_cmd->packet.cmd == DEV_CMD_PARAM_SET;


  if (p_cmd->packet.length >= (is_set ? 10 : 2))
  {
    id      = p_cmd->packet.data[0] | (p_cmd->packet.data[1] << 8);
    p_param = devGetParam(id, NULL);
  }

  if (p_param == NULL)
    err = ERR_PARAM_ID;
  else if (is_set && ((p_param->flags & DEV_PARAM_RO) || p_param->set == NULL))
    err = ERR_PARAM_RO;
  else if (is_set)
  {
    memcpy(&value, &p_cmd->packet.data[2], 4);
    if (!p_param->set(&value))
      err = ERR_PARAM_RANGE;
  }
  else if (p_param->get == NULL || !p_param->get(&value))
    err = ERR_PARAM_ID;

  if (err != OK)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, err, NULL, 0);
    return;
  }

  memset(resp_buf, 0, 10);
  resp_buf[0] = id & 0xFF;
  resp_buf[1] = id >> 8;
  memcpy(&resp_buf[2], &value, 4);
  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, resp_buf, 10);
}

#endif

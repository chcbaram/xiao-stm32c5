#include "common/dev/dev.h"
#include "usb/usb.h"
#include "FreeRTOS.h"
#include "task.h"


/*
 * dev — 장치 모듈 표 (63)
 *
 *   등록은 moduleInit() 안(스레드 시작 전)에서 끝나고 cmd 스레드는 읽기만 해서 잠금이 없다.
 *   DEV_INFO.flags: 앱은 부트 명령(FW_UPDATE)과 외부 플래시 받기(FW_STAGE)를 한다.
 *   STREAM · PARAM 비트는 하나라도 등록되면 켠다. stream_bw 는 아직 0 (64 확인 필요).
 *   파라미터 번호 = 등록 순서 (모듈 차례, 모듈 안에서는 표 차례).
 *
 *   스트림 묶음 (64 2절): 스트림마다 버퍼 두 개. 쓰는 쪽(wr)은 기능 모듈 스레드가 devStreamPush 로 채우고,
 *   차거나 · DEV_STREAM_FLUSH_MS 가 지나거나 · 표본을 놓치면 보낼 쪽으로 넘긴다(tx_ready).
 *   보낼 쪽이 아직 안 나갔으면 쓰는 쪽을 버리고 seq 만 올린다 (61 7절). 넘기는 곳만 임계 구역.
 *   패킷 시각: t0_us = 첫 표본 시각, dt_us = (마지막 - 처음) / (n - 1) 로 잰 간격 (표본 하나면 공칭 주기).
 */


static bool devModuleInit(void);
static void cliCmd(cli_args_t *args);

typedef struct
{
  dev_stream_t *p_stream;
  uint16_t      sample_len;
  uint8_t       n_max;
  volatile bool is_on;
  uint16_t      seq;

  uint8_t       buf[2][DEV_STREAM_DATA_MAX];
  uint8_t       wr; // 쓰는 버퍼 번호. 보낼 쪽 = wr ^ 1
  uint8_t       n;  // 쓰는 버퍼의 표본 수
  uint32_t      t0_us;
  uint32_t      last_us;
  uint32_t      t0_ms;
  volatile bool tx_ready;
  uint16_t      tx_len;

  uint32_t sample_cnt;
  uint32_t tx_cnt;
  uint32_t drop_cnt;    // 보낼 쪽이 밀려 버린 묶음
  uint32_t tx_fail_cnt; // cmdSend 가 다 못 쓴 패킷
  uint32_t gap_cnt;     // 표본을 놓쳐 끊은 묶음
} stream_t;


static uint16_t devStreamSampleLen(const dev_stream_t *p_stream);
static void     devStreamReset(stream_t *p_s);
static void     devStreamSwap(stream_t *p_s);

static const dev_mod_t *mod_tbl[DEV_MOD_MAX];
static uint8_t          mod_cnt = 0;
static stream_t         stream_tbl[DEV_STREAM_MAX];
static uint8_t          stream_cnt = 0;
static struct
{
  const dev_param_t *p_param;
  uint8_t            mod_idx;
} param_tbl[DEV_PARAM_MAX];
static uint16_t param_cnt = 0;


MODULE_DEF(dev)
{
  .name     = "dev",
  .priority = MODULE_PRI_HIGH,
  .init     = devModuleInit,
};




bool devModuleInit(void)
{
  cliAdd("dev", cliCmd);
  return true;
}

bool devAdd(const dev_mod_t *p_mod)
{
  if (p_mod == NULL || mod_cnt >= DEV_MOD_MAX)
  {
    logPrintf("[E_] devAdd() %s\n", p_mod != NULL ? p_mod->name : "NULL");
    return false;
  }

  if (p_mod->p_stream != NULL)
  {
    dev_stream_t *p_stream   = p_mod->p_stream;
    uint16_t      sample_len = devStreamSampleLen(p_stream);

    if (stream_cnt >= DEV_STREAM_MAX || sample_len == 0)
    {
      logPrintf("[E_] devAdd() %s stream\n", p_mod->name);
      return false;
    }
    p_stream->id      = stream_cnt;
    p_stream->mod_idx = mod_cnt;

    stream_t *p_s   = &stream_tbl[stream_cnt++];
    p_s->p_stream   = p_stream;
    p_s->sample_len = sample_len;
    p_s->n_max      = (DEV_STREAM_DATA_MAX - DEV_STREAM_HEAD_LEN) / sample_len;
    if (p_s->n_max > 255)
      p_s->n_max = 255;
    devStreamReset(p_s);
  }

  for (uint8_t i = 0; i < p_mod->param_count && p_mod->p_param != NULL; i++)
  {
    if (param_cnt >= DEV_PARAM_MAX)
    {
      logPrintf("[E_] devAdd() %s param\n", p_mod->name);
      return false;
    }
    param_tbl[param_cnt].p_param = &p_mod->p_param[i];
    param_tbl[param_cnt].mod_idx = mod_cnt;
    param_cnt++;
  }

  mod_tbl[mod_cnt++] = p_mod;
  return true;
}

void devGetInfo(dev_info_t *p_info)
{
  uint32_t uid[3];


  memset(p_info, 0, sizeof(dev_info_t));
  p_info->proto = DEV_PROTO_VER;
  p_info->flags = DEV_FLAG_FW_UPDATE | DEV_FLAG_FW_STAGE | (stream_cnt > 0 ? DEV_FLAG_STREAM : 0) | (param_cnt > 0 ? DEV_FLAG_PARAM : 0);
  usbGetUid(uid);
  memcpy(p_info->uid, uid, sizeof(p_info->uid));
  snprintf(p_info->model, sizeof(p_info->model), "%s", _DEF_BOARD_MODEL);
  snprintf(p_info->version, sizeof(p_info->version), "%s", _DEF_FIRMWATRE_VERSION);
  p_info->mod_count    = mod_cnt;
  p_info->stream_count = stream_cnt;
  p_info->param_count  = param_cnt;
  p_info->stream_bw    = 0;
}

uint8_t devGetModCount(void)
{
  return mod_cnt;
}

const dev_mod_t *devGetMod(uint8_t idx)
{
  if (idx >= mod_cnt)
    return NULL;
  return mod_tbl[idx];
}

uint16_t devGetParamCount(void)
{
  return param_cnt;
}

const dev_param_t *devGetParam(uint16_t id, uint8_t *p_mod_idx)
{
  if (id >= param_cnt)
    return NULL;
  if (p_mod_idx != NULL)
    *p_mod_idx = param_tbl[id].mod_idx;
  return param_tbl[id].p_param;
}

uint8_t devGetStreamCount(void)
{
  return stream_cnt;
}

const dev_stream_t *devGetStream(uint8_t id)
{
  if (id >= stream_cnt)
    return NULL;
  return stream_tbl[id].p_stream;
}

bool devStreamStart(uint8_t id)
{
  if (id >= stream_cnt)
    return false;

  stream_t *p_s = &stream_tbl[id];

  if (p_s->is_on)
    return true;
  taskENTER_CRITICAL();
  devStreamReset(p_s);
  p_s->is_on = true;
  taskEXIT_CRITICAL();
  return true;
}

bool devStreamStop(uint8_t id)
{
  if (id >= stream_cnt)
    return false;

  stream_tbl[id].is_on = false;
  return true;
}

void devStreamStopAll(void)
{
  for (uint8_t i = 0; i < stream_cnt; i++)
  {
    stream_tbl[i].is_on = false;
  }
}

bool devStreamIsOn(uint8_t id)
{
  return id < stream_cnt && stream_tbl[id].is_on;
}

void devStreamPush(dev_stream_t *p_stream, const void *p_sample, uint32_t time_us)
{
  stream_t *p_s = &stream_tbl[p_stream->id];
  uint32_t  dt_max_us;


  if (p_s->is_on != true)
    return;

  taskENTER_CRITICAL();
  if (p_s->n > 0)
  {
    // 공칭 간격의 1.5 배를 넘으면 표본을 놓쳤다 — 고른 간격이 깨지므로 여기서 끊는다
    dt_max_us = (uint32_t)(1.5e6f / p_stream->rate_hz);
    if (time_us - p_s->last_us > dt_max_us)
    {
      p_s->gap_cnt++;
      devStreamSwap(p_s);
    }
  }
  if (p_s->n == 0)
  {
    p_s->t0_us = time_us;
    p_s->t0_ms = millis();
  }
  memcpy(&p_s->buf[p_s->wr][DEV_STREAM_HEAD_LEN + p_s->n * p_s->sample_len], p_sample, p_s->sample_len);
  p_s->n++;
  p_s->last_us = time_us;
  p_s->sample_cnt++;

  if (p_s->n >= p_s->n_max)
    devStreamSwap(p_s);
  taskEXIT_CRITICAL();
}

const uint8_t *devStreamTxGet(uint8_t id, uint32_t *p_len)
{
  if (id >= stream_cnt)
    return NULL;

  stream_t *p_s = &stream_tbl[id];

  if (p_s->is_on != true)
    return NULL;

  taskENTER_CRITICAL();
  if (p_s->tx_ready != true && p_s->n > 0 && millis() - p_s->t0_ms >= DEV_STREAM_FLUSH_MS)
    devStreamSwap(p_s);
  taskEXIT_CRITICAL();

  if (p_s->tx_ready != true)
    return NULL;

  *p_len = p_s->tx_len;
  return p_s->buf[p_s->wr ^ 1];
}

void devStreamTxDone(uint8_t id, bool sent)
{
  if (id >= stream_cnt)
    return;

  stream_t *p_s = &stream_tbl[id];

  if (sent)
    p_s->tx_cnt++;
  else
    p_s->tx_fail_cnt++;
  p_s->tx_ready = false;
}


uint16_t devStreamSampleLen(const dev_stream_t *p_stream)
{
  uint16_t type_len;


  switch (p_stream->sample_type)
  {
    case DEV_SAMPLE_I16:
    case DEV_SAMPLE_U16:
      type_len = 2;
      break;

    case DEV_SAMPLE_I32:
    case DEV_SAMPLE_F32:
      type_len = 4;
      break;

    default:
      return 0;
  }
  if (p_stream->ch_count == 0 || p_stream->ch_count > DEV_CH_MAX || p_stream->p_ch == NULL || p_stream->rate_hz <= 0)
    return 0;
  return type_len * p_stream->ch_count;
}

void devStreamReset(stream_t *p_s)
{
  p_s->wr          = 0;
  p_s->n           = 0;
  p_s->seq         = 0;
  p_s->tx_ready    = false;
  p_s->sample_cnt  = 0;
  p_s->tx_cnt      = 0;
  p_s->drop_cnt    = 0;
  p_s->tx_fail_cnt = 0;
  p_s->gap_cnt     = 0;
}

// 임계 구역 안에서 부른다. 쓰는 쪽의 머리(seq · t0 · dt · n)를 채워 보낼 쪽으로 넘긴다
//
void devStreamSwap(stream_t *p_s)
{
  uint8_t *p = p_s->buf[p_s->wr];
  uint32_t dt_us;


  if (p_s->n == 0)
    return;

  if (p_s->tx_ready)
  {
    p_s->drop_cnt++;
    p_s->seq++;
    p_s->n = 0;
    return;
  }

  if (p_s->n > 1)
    dt_us = (p_s->last_us - p_s->t0_us) / (p_s->n - 1);
  else
    dt_us = (uint32_t)(1e6f / p_s->p_stream->rate_hz);

  p[0]  = p_s->seq >> 0;
  p[1]  = p_s->seq >> 8;
  p[2]  = p_s->t0_us >> 0;
  p[3]  = p_s->t0_us >> 8;
  p[4]  = p_s->t0_us >> 16;
  p[5]  = p_s->t0_us >> 24;
  p[6]  = dt_us >> 0;
  p[7]  = dt_us >> 8;
  p[8]  = dt_us >> 16;
  p[9]  = dt_us >> 24;
  p[10] = p_s->n;

  p_s->tx_len   = DEV_STREAM_HEAD_LEN + p_s->n * p_s->sample_len;
  p_s->tx_ready = true;
  p_s->seq++;
  p_s->wr ^= 1;
  p_s->n   = 0;
}


void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    dev_info_t info;

    devGetInfo(&info);
    cliPrintf("proto   : %d\n", info.proto);
    cliPrintf("flags   : 0x%04X\n", info.flags);
    cliPrintf("uid     : ");
    for (int i = 0; i < 12; i++)
    {
      cliPrintf("%02X", info.uid[i]);
    }
    cliPrintf("\n");
    cliPrintf("model   : %s\n", info.model);
    cliPrintf("version : %s\n", info.version);
    cliPrintf("mods    : %d, streams %d, params %d\n", info.mod_count, info.stream_count, info.param_count);
    cliPrintf("size    : %d B\n", (int)sizeof(dev_info_t));
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "list"))
  {
    cliPrintf("idx kind   inst ver flags name             pins\n");
    for (uint8_t i = 0; i < mod_cnt; i++)
    {
      const dev_mod_t *p_mod = mod_tbl[i];

      cliPrintf("%3d 0x%04X %4d %3d  0x%02X %-16s",
                i, p_mod->kind, p_mod->inst, p_mod->ver, p_mod->flags, p_mod->name);
      for (int p = 0; p < DEV_MOD_PIN_MAX; p++)
      {
        if (p_mod->pins[p] == DEV_NO_PIN)
          cliPrintf(" -");
        else
          cliPrintf(" D%d", p_mod->pins[p]);
      }
      cliPrintf("\n");
    }
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "stream"))
  {
    cliPrintf("id mod on  rate   ch  len  n_max  samples       tx  drop  fail  gap\n");
    for (uint8_t i = 0; i < stream_cnt; i++)
    {
      stream_t *p_s = &stream_tbl[i];

      cliPrintf("%2d %3d %2d %5d %4d %4d %6d %8d %8d %5d %5d %4d\n",
                i, p_s->p_stream->mod_idx, p_s->is_on, (int)p_s->p_stream->rate_hz, p_s->p_stream->ch_count,
                p_s->sample_len, p_s->n_max, (int)p_s->sample_cnt, (int)p_s->tx_cnt, (int)p_s->drop_cnt,
                (int)p_s->tx_fail_cnt, (int)p_s->gap_cnt);
    }
    ret = true;
  }

  if (args->argc == 2 && (args->isStr(0, "start") || args->isStr(0, "stop")))
  {
    uint8_t id = args->getData(1);
    bool    on = args->isStr(0, "start");

    cliPrintf("stream %d %s : %s\n", id, on ? "start" : "stop", (on ? devStreamStart(id) : devStreamStop(id)) ? "OK" : "Fail");
    ret = true;
  }

  // 파라미터: 목록 · 값 쓰기 (GUI 와 같은 get · set 콜백을 거친다)
  if (args->argc == 1 && args->isStr(0, "param"))
  {
    cliPrintf("id mod type flags name             value\n");
    for (uint16_t i = 0; i < param_cnt; i++)
    {
      const dev_param_t *p = param_tbl[i].p_param;
      dev_value_t        v = {0};

      cliPrintf("%2d %3d %4d  0x%02X %-16s ", i, param_tbl[i].mod_idx, p->type, p->flags, p->name);
      if (p->get == NULL || !p->get(&v))
        cliPrintf("-\n");
      else if (p->type == DEV_PARAM_FLOAT)
        cliPrintf("%d.%03d %s\n", (int)v.f, abs((int)(v.f * 1000) % 1000), p->unit);
      else
        cliPrintf("%d %s %s\n", (int)v.i, p->unit, p->labels != NULL ? p->labels : "");
    }
    ret = true;
  }

  if (args->argc == 3 && args->isStr(0, "param"))
  {
    uint16_t           id = args->getData(1);
    const dev_param_t *p  = devGetParam(id, NULL);
    dev_value_t        v;

    if (p == NULL || p->set == NULL)
    {
      cliPrintf("param %d : no param or read only\n", id);
    }
    else
    {
      if (p->type == DEV_PARAM_FLOAT)
        v.f = args->getFloat(2);
      else
        v.i = args->getData(2);
      cliPrintf("param %d : %s\n", id, p->set(&v) ? "OK" : "Fail");
    }
    ret = true;
  }

  if (ret == false)
  {
    cliPrintf("dev info\n");
    cliPrintf("dev list\n");
    cliPrintf("dev stream\n");
    cliPrintf("dev start|stop id\n");
    cliPrintf("dev param [id value]\n");
  }
}

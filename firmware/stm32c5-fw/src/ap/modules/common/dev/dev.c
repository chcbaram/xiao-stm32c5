#include "common/dev/dev.h"
#include "usb/usb.h"


/*
 * dev — 장치 모듈 표 (63)
 *
 *   등록은 moduleInit() 안(스레드 시작 전)에서 끝나고 cmd 스레드는 읽기만 해서 잠금이 없다.
 *   DEV_INFO.flags: 앱은 부트 명령(FW_UPDATE)과 외부 플래시 받기(FW_STAGE)를 한다.
 *   STREAM · PARAM 비트는 64 · 65 에서 생길 때 켠다. stream_bw 는 64 에서 재서 넣는다 (그때까지 0).
 */


static bool devModuleInit(void);
static void cliCmd(cli_args_t *args);

static const dev_mod_t *mod_tbl[DEV_MOD_MAX];
static uint8_t          mod_cnt = 0;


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
  mod_tbl[mod_cnt++] = p_mod;
  return true;
}

void devGetInfo(dev_info_t *p_info)
{
  uint32_t uid[3];


  memset(p_info, 0, sizeof(dev_info_t));
  p_info->proto = DEV_PROTO_VER;
  p_info->flags = DEV_FLAG_FW_UPDATE | DEV_FLAG_FW_STAGE;
  usbGetUid(uid);
  memcpy(p_info->uid, uid, sizeof(p_info->uid));
  snprintf(p_info->model, sizeof(p_info->model), "%s", _DEF_BOARD_MODEL);
  snprintf(p_info->version, sizeof(p_info->version), "%s", _DEF_FIRMWATRE_VERSION);
  p_info->mod_count    = mod_cnt;
  p_info->stream_count = 0;
  p_info->param_count  = 0;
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

  if (ret == false)
  {
    cliPrintf("dev info\n");
    cliPrintf("dev list\n");
  }
}

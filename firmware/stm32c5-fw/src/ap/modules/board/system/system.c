#include "module.h"
#include "common/dev/dev.h"


/*
 * system — 장치 모듈 SYSTEM (61 9절, 보드 전체)
 *
 *   63: GUI 모듈 목록에 알리기만 한다.
 *   65: 업타임 · CPU · 힙 · 리셋 원인(읽기 전용), Reset · Boot · UF2 (ACTION).
 */


static bool systemModuleInit(void);

static const dev_mod_t system_dev =
{
  .kind  = DEV_KIND_SYSTEM,
  .inst  = 0,
  .ver   = 1,
  .flags = DEV_MOD_ENABLED,
  .name  = "SYSTEM",
  .pins  = {DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN}, // 보드 전체라 핀이 없다
};


MODULE_DEF(system)
{
  .name     = "system",
  .priority = MODULE_PRI_2, // 늘 idx 0 (63 4절)
  .init     = systemModuleInit,
};




bool systemModuleInit(void)
{
  return devAdd(&system_dev);
}

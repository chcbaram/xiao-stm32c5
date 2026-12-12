#include "module.h"
#include "common/dev/dev.h"


/*
 * button — 장치 모듈 BUTTON (61 9절, BOOT 버튼 PH2)
 *
 *   63: GUI 모듈 목록에 알리기만 한다.
 *   65: 눌림 · 뗌 알림 (MOD_EVENT).
 */


static bool buttonModuleInit(void);

static const dev_mod_t button_dev =
{
  .kind  = DEV_KIND_BUTTON,
  .inst  = 0,
  .ver   = 1,
  .flags = DEV_MOD_ENABLED,
  .name  = "BUTTON",
  .pins  = {DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN}, // PH2 는 XIAO D 핀이 아니다
};


MODULE_DEF(button)
{
  .name     = "button",
  .priority = MODULE_PRI_NORMAL,
  .init     = buttonModuleInit,
};




bool buttonModuleInit(void)
{
  return devAdd(&button_dev);
}

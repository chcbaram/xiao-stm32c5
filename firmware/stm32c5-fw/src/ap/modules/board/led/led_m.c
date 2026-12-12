#include "module.h"
#include "common/dev/dev.h"


/*
 * led — 장치 모듈 LED (61 9절, PB12)
 *
 *   63: GUI 모듈 목록에 알리기만 한다.
 *   65: 켜기 · 깜박 주기 파라미터. 그때 apMain 의 깜박임을 이 모듈로 옮긴다.
 */


static bool ledModuleInit(void);

static const dev_mod_t led_dev =
{
  .kind  = DEV_KIND_LED,
  .inst  = 0,
  .ver   = 1,
  .flags = DEV_MOD_ENABLED,
  .name  = "LED",
  .pins  = {DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN}, // PB12 는 XIAO D 핀이 아니다
};


MODULE_DEF(led)
{
  .name     = "led",
  .priority = MODULE_PRI_NORMAL,
  .init     = ledModuleInit,
};




bool ledModuleInit(void)
{
  return devAdd(&led_dev);
}

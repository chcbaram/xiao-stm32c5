#include "module.h"
#include "usb/usb.h"


#ifdef _USE_HW_USB


/*
 * usb — TinyUSB 장치 처리 (부트로더, 41)
 *
 * 앱은 usb 스레드로 돌리지만 부트로더는 RTOS 가 없어 update 로 돈다.
 * init 에서 usbInit() · cdcInit() — boot 모듈(HIGH)이 머물기로 정한 뒤에만 여기까지 온다 (42).
 * update 에서 tud_task 를 계속 부른다.
 */


static bool usbModuleInit(void);
static void usbModuleUpdate(void const *arg);

MODULE_DEF(usb)
{
  .name     = "usb",
  .priority = MODULE_PRI_1,
  .init     = usbModuleInit,
  .update   = usbModuleUpdate,
};




static bool usbModuleInit(void)
{
  bool ret;

  ret  = usbInit();
  ret &= cdcInit();
  return ret;
}

static void usbModuleUpdate(void const *arg)
{
  (void)arg;

  usbUpdate();
}

#endif

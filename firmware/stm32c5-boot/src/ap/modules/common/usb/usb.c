#include "module.h"
#include "usb/usb.h"


#ifdef _USE_HW_USB


/*
 * usb — TinyUSB 장치 처리 (부트로더, 41)
 *
 * 앱은 usb 스레드(usb_thread.c)로 돌리지만 부트로더는 RTOS 가 없어 update 로 돈다.
 * usbInit() · cdcInit() 은 hwInit() 이 이미 했다. 여기서는 tud_task 만 계속 부른다.
 */


static void usbModuleUpdate(void const *arg);

MODULE_DEF(usb)
{
  .name     = "usb",
  .priority = MODULE_PRI_HIGH,
  .update   = usbModuleUpdate,
};




static void usbModuleUpdate(void const *arg)
{
  (void)arg;

  usbUpdate();
}

#endif

#include "module.h"


#ifdef _USE_HW_USB
#include "usb/usb.h"
#include "cdc.h"


/*
 * usb — TinyUSB 스택을 돌리는 스레드 (22)
 *
 * tud_task() 를 계속 불러야 열거 · 전송이 진행된다. 이벤트 큐에서 블로킹하다가
 * 이벤트가 오면 CLI 스레드를 선점한다 (우선순위 AboveNormal, NUCLEO 와 같다).
 * USB · CDC 는 hwInit 이 켠다 (NUCLEO 와 같다, 13 7절 #3). 이 모듈은 스레드만.
 */


static bool usbModuleInit(void);
static void usbThread(void const *arg);

MODULE_DEF(usb)
{
  .name     = "usb",
  .priority = MODULE_PRI_HIGH,
  .init     = usbModuleInit,
};

bool usbModuleInit(void)
{
  return threadCreate("usb", usbThread, NULL, _HW_DEF_THREAD_USB_PRI, _HW_DEF_THREAD_USB_STACK);
}

void usbThread(void const *arg)
{
  (void)arg;

  logPrintf("[OK] Thread Started : USB\n");
  while (1)
  {
    usbUpdate();
  }
}

#endif

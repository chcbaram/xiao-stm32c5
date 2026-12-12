#include "module.h"


#ifdef _USE_HW_USB
#include "usb/usb.h"
#include "cdc.h"


/*
 * usb_thread — TinyUSB 스택을 돌리는 스레드 (22)
 *
 * tud_task() 를 계속 불러야 열거 · 전송이 진행된다. 이벤트 큐에서 블로킹하다가
 * 이벤트가 오면 CLI 스레드를 선점한다 (우선순위 AboveNormal, NUCLEO 와 같다).
 * cli · log 보다 먼저 연다 (MODULE_PRI_HIGH).
 */


static bool usbThreadInit(void);
static void usbThread(void const *arg);

MODULE_DEF(usb)
{
  .name     = "usb",
  .priority = MODULE_PRI_HIGH,
  .init     = usbThreadInit,
};




static bool usbThreadInit(void)
{
  bool ret;

  ret  = usbInit();
  ret &= cdcInit();
  ret &= threadCreate("usb", usbThread, NULL, _HW_DEF_THREAD_USB_PRI, _HW_DEF_THREAD_USB_STACK);
  return ret;
}

static void usbThread(void const *arg)
{
  (void)arg;

  logPrintf("[OK] Thread Started : USB\n");
  while (1)
  {
    usbUpdate();
  }
}

#endif

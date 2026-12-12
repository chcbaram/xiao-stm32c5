#ifndef USB_H_
#define USB_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "hw_def.h"

#ifdef _USE_HW_USB
#include "tusb.h"


#define USB_VID   0xCAFE    // TinyUSB 시험용 VID — 개발용 (공개 배포 전에 정한다, 40 확인 필요)
#define USB_PID   0x40C5


bool     usbInit(void);       // 클럭 · 인터럽트 · TinyUSB 스택. 스레드는 ap 의 usb 모듈이 만든다
bool     usbUpdate(void);     // tud_task() — 이벤트가 올 때까지 블로킹
bool     usbIsConnect(void);  // 호스트에 붙어 열거됐다
uint32_t usbGetUid(uint32_t *p_uid);   // 칩 UID 96 비트
size_t   usbGetSerial(uint16_t desc_str1[], size_t max_chars);

#endif

#ifdef __cplusplus
}
#endif

#endif

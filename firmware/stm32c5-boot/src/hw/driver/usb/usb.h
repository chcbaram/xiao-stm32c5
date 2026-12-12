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


bool     usbInit(void);       // 클럭 · 인터럽트 · TinyUSB 스택. ap 의 usb 모듈이 update 로 부른다
bool     usbUpdate(void);     // tud_task() — OS 없음: 할 일을 처리하고 바로 돌아온다
bool     usbIsConnect(void);  // 호스트에 붙어 열거됐다
void     usbDeInit(void);     // 앱으로 점프하기 전에 떼고 리셋한다 (42)
uint32_t usbGetUid(uint32_t *p_uid);   // 칩 UID 96 비트
size_t   usbGetSerial(uint16_t desc_str1[], size_t max_chars);

#endif

#ifdef __cplusplus
}
#endif

#endif

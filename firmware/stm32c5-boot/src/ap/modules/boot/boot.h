#ifndef BOOT_H_
#define BOOT_H_


#include "ap_def.h"


// 앱 영역 이미지 판정 단계 (FRDM-IMXRT1186 · N657X0 와 값이 같다. RAW 는 쓰지 않는다)
typedef enum
{
  BOOT_IMG_NONE = 0,
  BOOT_IMG_RAW,
  BOOT_IMG_VER,         // firm_ver_t 는 있지만 TAG 가 없거나 맞지 않는다
  BOOT_IMG_TAG,         // TAG · 이미지 CRC · firm_ver_t 까지 맞다 → 점프할 수 있다
} BootImgType_t;


bool          bootIsUpdate(void);         // 외부 플래시에 옮길 새 이미지가 있다 (상태 READY · COPYING, 46)
uint16_t      bootUpdateFirm(void);       // 새 이미지를 앱 영역으로 옮긴다. OK · ERR_BOOT_xxx
BootImgType_t bootVerifyFirm(void);
uint16_t      bootJumpFirm(void);         // 앱 검사 → 점프. 성공하면 돌아오지 않는다. 돌아오면 ERR_BOOT_xxx
const char   *bootImgStr(BootImgType_t img);
bool          bootGetTag(firm_tag_t *p_tag);
bool          bootGetVer(firm_ver_t *p_ver);
bool          bootWriteTag(uint32_t fw_size, uint16_t *p_crc);   // 내장 앱 CRC 를 계산해 TAG 를 쓴다


#endif

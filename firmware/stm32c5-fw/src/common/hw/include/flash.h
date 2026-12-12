#ifndef FLASH_H_
#define FLASH_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "hw_def.h"


#ifdef _USE_HW_FLASH


bool flashInit(void);
bool flashErase(uint32_t addr, uint32_t length);
bool flashWrite(uint32_t addr, uint8_t *p_data, uint32_t length);
bool flashRead(uint32_t addr, uint8_t *p_data, uint32_t length);

// 지우기 · 쓰기가 허용되는 범위인지 (실제로 쓰지 않는다). 거부 이유를 p_reason 에
//   TinyUF2 (0x0800_0000 ~ 0x0800_7FFF), 지금 돌고 있는 이미지, 플래시 밖은 거부한다
bool flashIsAllowed(uint32_t addr, uint32_t length, const char **p_reason);


#endif


#ifdef __cplusplus
}
#endif

#endif 
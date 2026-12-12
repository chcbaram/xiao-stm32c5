#ifndef WDG_H_
#define WDG_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "hw_def.h"

#ifdef _USE_HW_WDG


bool wdgInit(void);
bool wdgBegin(uint32_t time_ms); // IWDG 시작. 1 ms 단위, 최대 4095 ms. 한 번 켜면 시스템 리셋 전에는 끌 수 없다
bool wdgRefresh(void);
bool wdgIsBegin(void);


#endif

#ifdef __cplusplus
}
#endif

#endif

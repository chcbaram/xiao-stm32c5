#ifndef HEATER_H_
#define HEATER_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "hw_def.h"

#ifdef _USE_HW_HEATER


bool heaterInit(void);
void heaterOn(void);
void heaterOff(void);
bool heaterIsOn(void);

#endif

#ifdef __cplusplus
}
#endif

#endif

#ifndef RTOS_H_
#define RTOS_H_


#ifdef __cplusplus
extern "C" {
#endif


#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "cmsis_os2.h"
#include "cpu_utils.h"


void rtosFatal(const char *msg);


#ifdef __cplusplus
}
#endif


#endif

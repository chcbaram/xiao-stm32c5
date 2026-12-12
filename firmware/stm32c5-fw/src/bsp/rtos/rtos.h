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


void rtosFatal(const char *msg);          // 기록 → LED 2 초 → 리셋 (24)
void rtosFatalBlink(uint32_t time_ms);    // 인터럽트가 꺼져도 도는 LED 10 Hz 깜박임
void faultRecord(const char *p_msg, uint32_t *p_stack);   // hw 의 fault.c 가 준다 (bsp 에는 약한 빈 함수)


#ifdef __cplusplus
}
#endif


#endif

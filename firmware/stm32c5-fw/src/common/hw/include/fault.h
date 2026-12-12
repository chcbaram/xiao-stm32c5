#ifndef FAULT_H_
#define FAULT_H_

#ifdef __cplusplus
 extern "C" {
#endif

#include "hw_def.h"

#ifdef _USE_HW_FAULT

typedef struct
{
  uint32_t magic_number;
  uint32_t count;           // 전원 인가 뒤 폴트 횟수 (NO_INIT 이 살아 있는 동안)
  uint32_t uptime_ms;       // 폴트 때의 millis()
  bool     is_reg;
  uint32_t REG_R0;
  uint32_t REG_R1;
  uint32_t REG_R2;
  uint32_t REG_R3;
  uint32_t REG_R12;
  uint32_t REG_LR;
  uint32_t REG_PC;
  uint32_t REG_PSR;
  uint32_t CFSR;            // SCB 폴트 상태 (MMFSR · BFSR · UFSR)
  uint32_t HFSR;
  uint32_t MMFAR;
  uint32_t BFAR;
  char     msg[32];
  char     task[16];        // 폴트 때 돌던 스레드
} fault_log_t;


bool faultInit(void);
bool faultReset(const char *p_msg, uint32_t *p_stack);   // 기록하고 리셋한다
void faultRecord(const char *p_msg, uint32_t *p_stack);  // 기록만 한다

#endif

#ifdef __cplusplus
}
#endif

#endif

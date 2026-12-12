#ifndef CMD_DEV_H_
#define CMD_DEV_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "ap_def.h"


#ifdef _USE_HW_CMD

bool cmdDevProcess(cmd_t *p_cmd); // 장치 공통 명령이면 응답하고 true, 아니면 false (cmd_boot 이 받는다)

#endif

#ifdef __cplusplus
}
#endif

#endif

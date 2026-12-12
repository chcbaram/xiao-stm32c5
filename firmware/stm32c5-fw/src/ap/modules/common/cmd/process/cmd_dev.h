#ifndef CMD_DEV_H_
#define CMD_DEV_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "ap_def.h"


#ifdef _USE_HW_CMD

bool cmdDevProcess(cmd_t *p_cmd);                   // 장치 공통 명령이면 응답하고 true, 아니면 false (cmd_boot 이 받는다)
void cmdDevAttach(cmd_driver_t *p_driver);          // 채널을 연 뒤 한 번: 모듈 attach 콜백에 드라이버를 건넨다
void cmdDevUpdate(cmd_t *p_cmd, bool is_connected); // 매 바퀴: 찬 스트림 묶음을 STREAM 패킷으로. 끊기면 모두 멈춘다

#endif

#ifdef __cplusplus
}
#endif

#endif

#ifndef UPD_H_
#define UPD_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "hw_def.h"


#ifdef _USE_HW_UPD


typedef enum
{
  UPD_STATE_NONE = 0,
  UPD_STATE_RECEIVING,
  UPD_STATE_READY,
  UPD_STATE_COPYING,
  UPD_STATE_VERIFY,
  UPD_STATE_ROLLBACK,
  UPD_STATE_MAX
} UpdState_t;

typedef enum
{
  UPD_RESULT_NONE = 0,
  UPD_RESULT_OK,
  UPD_RESULT_NEW_CRC,           // 새 이미지 슬롯이 틀렸다 → 옮기지 않았다
  UPD_RESULT_BAK_ERR,           // 백업을 뜨다 실패 → 옮기지 않았다
  UPD_RESULT_COPY_ERR,          // 옮긴 뒤 내장 플래시 CRC 가 틀렸다
  UPD_RESULT_ROLLBACK,
  UPD_RESULT_MAX
} UpdResult_t;

typedef struct
{
  uint32_t magic;
  uint32_t seq;
  uint32_t state;
  uint32_t new_size;
  uint32_t new_crc;
  char     new_version[32];
  uint32_t bak_size;
  uint32_t bak_crc;
  uint8_t  boot_try;
  uint8_t  boot_try_max;
  uint8_t  last_result;
  uint8_t  reserved;
  uint32_t apply_ms;
  uint32_t rec_crc;
} upd_state_t;


bool updInit(void);
bool updIsInit(void);
bool updGetState(upd_state_t *p_state);
bool updSetState(upd_state_t *p_state);
const char *updStateStr(uint32_t state);
const char *updResultStr(uint32_t result);

bool updCalcCrc(uint32_t addr, uint32_t length, uint16_t *p_crc);


#endif


#ifdef __cplusplus
}
#endif

#endif

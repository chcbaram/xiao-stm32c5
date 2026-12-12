#ifndef CMD_H_
#define CMD_H_

#ifdef __cplusplus
 extern "C" {
#endif

#include "hw_def.h"


/*
 * cmd 패킷 (43, [61](../../../../docs/61-device-protocol.md) 1절) — FRDM-IMXRT1186 cmd.h 를 가져왔다.
 *   02 FD | TYPE | CMD u16 | ERR u16 | LEN u16 | DATA | CHECKSUM
 * 전송 계층은 cmd_driver_t 함수 포인터로 받는다 (CDC 1 · UART, 13 3절).
 * 보율 명령(BOOT_CMD_BAUD)은 USB CDC 라 쓰지 않아 set_baud · get_baud 를 뺐다.
 */


#ifdef _USE_HW_CMD


#define CMD_MAX_DATA_LENGTH   HW_CMD_MAX_DATA_LENGTH


#define CMD_OK      0x0000



// clang-format off
typedef enum CmdType
{
  PKT_TYPE_CMD        = 0x00,
  PKT_TYPE_RESP       = 0x01,
  PKT_TYPE_EVENT      = 0x02,
  PKT_TYPE_LOG        = 0x03,
  PKT_TYPE_PING       = 0x04,
  PKT_TYPE_STREAM     = 0x07,   // CMD = 스트림 번호 (61 7절, 64)
} CmdType_t;
// clang-format on


typedef struct
{
  CmdType_t type;
  uint16_t  cmd;
  uint16_t  err_code;
  uint16_t  length;
  uint8_t   check_sum;
  uint8_t   check_sum_recv;
  uint8_t   buffer[CMD_MAX_DATA_LENGTH + 10];
  uint8_t  *data;
} cmd_packet_t;


typedef struct cmd_driver_t_ cmd_driver_t;

typedef struct cmd_driver_t_
{
  uint32_t  args[32];

  bool     (*open)(void *args);
  bool     (*close)(void *args);  
  uint32_t (*available)(void *args);
  bool     (*flush)(void *args);
  uint8_t  (*read)(void *args);
  uint32_t (*write)(void *args, uint8_t *p_data, uint32_t length);  
} cmd_driver_t;


typedef struct
{
  bool      is_init;
  bool      is_open;
  
  uint8_t   state;
  uint32_t  pre_time;
  uint32_t  index;

  cmd_driver_t *p_driver;

  cmd_packet_t  packet;
} cmd_t;


void cmdInit(cmd_t *p_cmd, cmd_driver_t *p_driver);
bool cmdOpen(cmd_t *p_cmd);
bool cmdClose(cmd_t *p_cmd);
bool cmdIsBusy(cmd_t *p_cmd);
bool cmdReceivePacket(cmd_t *p_cmd);

bool cmdSend(cmd_t *p_cmd, CmdType_t type, uint16_t cmd, uint16_t err_code, uint8_t *p_data, uint32_t length);
bool cmdSendType(cmd_t *p_cmd, CmdType_t type, uint8_t *p_data, uint32_t length);
bool cmdSendCmd(cmd_t *p_cmd, uint16_t cmd, uint8_t *p_data, uint32_t length);
bool cmdSendResp(cmd_t *p_cmd, uint16_t cmd, uint16_t err_code, uint8_t *p_data, uint32_t length);
bool cmdSendCmdRxResp(cmd_t *p_cmd, uint16_t cmd, uint8_t *p_data, uint32_t length, uint32_t timeout);


#endif

#ifdef __cplusplus
 }
#endif


#endif 
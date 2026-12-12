#ifndef DEV_H_
#define DEV_H_


#include "ap_def.h"


/*
 * dev — 장치 모듈 표. 보드가 GUI 에 자기를 설명하는 창구 (63, 61 4 · 5 · 9절)
 *
 *   기능 모듈이 init 에서 devAdd() 로 장치 모듈 설명을 등록한다. idx = 등록 순서.
 *   cmd (process/cmd_dev.c) 가 DEV_INFO · MOD_LIST 를 받으면 여기서 읽는다.
 *   파라미터 (61 6절): 모듈이 dev_param_t 표를 p_param 에 걸면 devAdd 가 등록 순서대로 번호를 매긴다.
 *   값을 읽고 쓰는 것은 모듈의 get · set 콜백 (cmd 스레드 문맥). set 은 실제로 들어간 값을 돌려준다.
 *   모듈 명령 (66b): 모듈이 dev_mod_t 의 process · update 콜백을 걸면 cmd_dev 가 cmd 스레드에서 부른다.
 *   자기 스레드에서 보내는 모듈은 attach 콜백으로 cmd 가 연 드라이버를 한 번 받는다 (README 14, CAN).
 *   dev 는 기능 모듈도 cmd 도 부르지 않는다 (63 3절).
 */
#define DEV_PROTO_VER        1
#define DEV_MOD_MAX          16

#define DEV_CMD_INFO         0x0100
#define DEV_CMD_MOD_LIST     0x0101
#define DEV_CMD_STREAM_DESC  0x0110
#define DEV_CMD_STREAM_START 0x0111
#define DEV_CMD_STREAM_STOP  0x0112
#define DEV_CMD_PARAM_DESC   0x0120
#define DEV_CMD_PARAM_GET    0x0121
#define DEV_CMD_PARAM_SET    0x0122

// DEV_INFO.flags
#define DEV_FLAG_BOOTLOADER  (1 << 0)
#define DEV_FLAG_FW_UPDATE   (1 << 1)
#define DEV_FLAG_STREAM      (1 << 2)
#define DEV_FLAG_PARAM       (1 << 3)
#define DEV_FLAG_FW_STAGE    (1 << 4)

// dev_mod_t.flags
#define DEV_MOD_HAS_STREAM   (1 << 0)
#define DEV_MOD_HAS_PARAM    (1 << 1)
#define DEV_MOD_HAS_EVENT    (1 << 2)
#define DEV_MOD_HAS_CMD      (1 << 3)
#define DEV_MOD_ENABLED      (1 << 4)

#define DEV_NO_PIN           0xFF

// 모듈 종류 (61 9절). GUI proto 의 dev::kind 와 같은 번호
#define DEV_KIND_SYSTEM      0x0001
#define DEV_KIND_LED         0x0002
#define DEV_KIND_BUTTON      0x0003
#define DEV_KIND_IMU         0x0010
#define DEV_KIND_BATTERY     0x0011
#define DEV_KIND_QSPI_FLASH  0x0012
#define DEV_KIND_GPIO        0x0020
#define DEV_KIND_ADC         0x0021
#define DEV_KIND_PWM         0x0022
#define DEV_KIND_I2C_BUS     0x0023
#define DEV_KIND_CAN         0x0030
#define DEV_KIND_GENERIC     0xFFFF

#define DEV_MOD_NAME_LEN     16
#define DEV_MOD_PIN_MAX      4

/*
 * 스트림 (64, 61 7절)
 *
 *   기능 모듈이 dev_mod_t.p_stream 에 설명을 달아 devAdd 하면 스트림 번호(id)가 등록 순서로 붙는다.
 *   모듈은 표본마다 devStreamPush() — 켜져 있지 않으면 바로 돌아온다.
 *   dev 는 스트림마다 묶음 버퍼 두 개를 쥐고, cmd 가 devStreamTxGet() 으로 꺼내 STREAM 패킷으로 보낸다.
 *   한 패킷 안의 표본은 늘 고른 간격이다: 표본을 놓쳐 간격이 1.5 dt 를 넘으면 묶음을 끊는다.
 */
#define DEV_STREAM_MAX       4
#define DEV_CH_MAX           16
#define DEV_CH_NAME_LEN      12
#define DEV_CH_UNIT_LEN      8
#define DEV_STREAM_HEAD_LEN  11   // seq 2 · t0_us 4 · dt_us 4 · n 1
#define DEV_STREAM_DATA_MAX  1024 // STREAM 패킷 DATA 최대 (HW_CMD_MAX_DATA_LENGTH)
#define DEV_STREAM_FLUSH_MS  10   // 묶음을 이만큼 넘게 쥐지 않는다

#define DEV_PARAM_MAX        32
#define DEV_PARAM_NAME_LEN   16
#define DEV_PARAM_UNIT_LEN   8

#define DEV_PARAM_BOOL       0
#define DEV_PARAM_INT        1
#define DEV_PARAM_FLOAT      2
#define DEV_PARAM_ENUM       3
#define DEV_PARAM_ACTION     4
#define DEV_PARAM_TEXT       5

#define DEV_PARAM_RO         (1 << 0)
#define DEV_PARAM_PERSIST    (1 << 1)
#define DEV_PARAM_LIVE       (1 << 2)

#define DEV_SAMPLE_I16       0
#define DEV_SAMPLE_I32       1
#define DEV_SAMPLE_F32       2
#define DEV_SAMPLE_U16       3

typedef struct
{
  char  name[DEV_CH_NAME_LEN];
  char  unit[DEV_CH_UNIT_LEN];
  float scale;  // 화면 값 = (원시 + offset) × scale
  float offset; // 원시 단위
} dev_ch_t;

typedef struct
{
  uint8_t   sample_type; // DEV_SAMPLE_xxx (모든 채널 같은 형)
  uint8_t   ch_count;
  dev_ch_t *p_ch;    // RAM — 범위를 바꾸면 모듈이 scale 을 고친다
  float     rate_hz; // 공칭 주기. 패킷의 dt_us 는 잰 값

  uint8_t id;      // devAdd 가 채운다
  uint8_t mod_idx; // devAdd 가 채운다
} dev_stream_t;

// 파라미터 값 8 B 의 앞 4 B. BOOL · INT · ENUM(선택지 번호) 은 i, FLOAT 는 f
typedef union
{
  int32_t i;
  float   f;
} dev_value_t;

typedef struct
{
  uint8_t     type;  // DEV_PARAM_xxx
  uint8_t     flags; // DEV_PARAM_RO …
  uint8_t     widget;
  const char *name;
  const char *unit;
  float       min;
  float       max;
  float       step;
  const char *labels; // ENUM 선택지 "a|b|c", 아니면 NULL

  bool (*get)(dev_value_t *p_value);
  bool (*set)(dev_value_t *p_value); // 들어간 값으로 고쳐 준다. 범위 밖이면 false
} dev_param_t;

typedef struct
{
  uint16_t           kind;
  uint8_t            inst;
  uint8_t            ver;
  uint8_t            flags;
  char               name[DEV_MOD_NAME_LEN];
  uint8_t            pins[DEV_MOD_PIN_MAX]; // XIAO D 번호, 없으면 DEV_NO_PIN
  dev_stream_t      *p_stream;              // 없으면 NULL (HAS_STREAM 비트와 같이)
  const dev_param_t *p_param;               // 없으면 NULL (HAS_PARAM 비트와 같이)
  uint8_t            param_count;

  // 모듈 명령 (HAS_CMD, 66b). cmd 스레드 문맥에서 cmd_dev 가 부른다 — 모듈은 cmd 를 부르지 않는다
  bool (*process)(cmd_t *p_cmd);                  // 맡는 명령이면 응답하고 true
  void (*update)(cmd_t *p_tx, bool is_connected); // 매 바퀴. 모듈이 먼저 보내는 패킷 (EVENT · 데이터)
  void (*attach)(cmd_driver_t *p_driver);         // cmd 가 채널을 연 뒤 한 번. 자기 스레드에서 보낼 드라이버
} dev_mod_t;

// DEV_INFO 응답 그대로 (61 4절, 88 B)
typedef struct __attribute__((packed))
{
  uint16_t proto;
  uint16_t flags;
  uint8_t  uid[12];
  char     model[32];
  char     version[32];
  uint8_t  mod_count;
  uint8_t  stream_count;
  uint16_t param_count;
  uint32_t stream_bw;
} dev_info_t;

bool             devAdd(const dev_mod_t *p_mod); // 표가 차면 false
void             devGetInfo(dev_info_t *p_info);
uint8_t          devGetModCount(void);
const dev_mod_t *devGetMod(uint8_t idx); // 없으면 NULL

uint16_t           devGetParamCount(void);
const dev_param_t *devGetParam(uint16_t id, uint8_t *p_mod_idx); // 없으면 NULL

uint8_t             devGetStreamCount(void);
const dev_stream_t *devGetStream(uint8_t id); // 없으면 NULL
bool                devStreamStart(uint8_t id);
bool                devStreamStop(uint8_t id);
void                devStreamStopAll(void);
bool                devStreamIsOn(uint8_t id);
void                devStreamPush(dev_stream_t *p_stream, const void *p_sample, uint32_t time_us);
const uint8_t      *devStreamTxGet(uint8_t id, uint32_t *p_len); // 보낼 묶음 (STREAM DATA), 없으면 NULL
void                devStreamTxDone(uint8_t id, bool sent);


#endif

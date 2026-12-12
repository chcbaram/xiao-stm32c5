#ifndef BOOT_CMD_H_
#define BOOT_CMD_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "def.h"


/*
 * 부트 · 업데이트 cmd 셋 (43, 61 3절). 부트로더(stm32c5-boot)와 앱(stm32c5-fw)이 같은 정의를 쓴다.
 * 두 프로젝트에 같은 파일을 둔다 (독립 프로젝트, 41). 고치면 둘 다 고친다.
 * 명령 번호 · 응답 구조는 FRDM-IMXRT1186 boot_cmd.h 와 같다 — tools/cmdproto.py 를 거의 그대로 쓴다.
 *
 *   명령          부트로더                                  앱
 *   INFO          mode BOOT                                 mode APP
 *   VERSION       내장 플래시의 앱 판정 · TAG · firm_ver_t   같다
 *   FW_BEGIN~END  내장 플래시 앱 영역에 쓴다 (대상 FW 만)   (46 에서 외부 플래시 슬롯)
 *   FW_UPDATE     앱으로 점프                               부팅 요청을 남기고 리셋 → 부트로더에 머문다
 *   FW_JUMP       앱으로 점프                               —
 *   RESET         리셋                                      리셋
 */
#define BOOT_CMD_INFO             0x0000
#define BOOT_CMD_VERSION          0x0001
#define BOOT_CMD_FW_BEGIN         0x0002    // [size:4] [target:1]
#define BOOT_CMD_FW_ERASE         0x0003
#define BOOT_CMD_FW_WRITE         0x0004    // [offset:4] [data]   offset 은 16 바이트 단위
#define BOOT_CMD_FW_READ          0x0005    // [offset:4] [len:4] [target:1]
#define BOOT_CMD_FW_END           0x0006    // -> [size:4] [crc:4]
#define BOOT_CMD_FW_VERIFY        0x0007
#define BOOT_CMD_FW_UPDATE        0x0008
#define BOOT_CMD_FW_JUMP          0x0009
#define BOOT_CMD_BAUD             0x0020    // USB CDC 라 쓰지 않는다 (WRONG_CMD)
#define BOOT_CMD_RESET            0x0021

#define BOOT_TARGET_FW            0         // 앱 (TAG 는 부트로더가 FW_END 에서 쓴다)
#define BOOT_TARGET_BOOT          1         // 읽기만. 부트로더는 UF2 로만 고친다 (40 1절)
#define BOOT_TARGET_DATA          2         // 없음 (46 에서 외부 플래시)

#define BOOT_CMD_VER              1

#define HW_DEV_MODE_BOOT          0
#define HW_DEV_MODE_APP           1


/*
 * INFO 응답. 앞 104 바이트는 FRDM · weact 와 같다. cmd_ver 부터가 확장이다.
 */
typedef struct
{
  uint32_t magic;
  uint32_t mode;              // HW_DEV_MODE_BOOT / HW_DEV_MODE_APP
  uint32_t boot_addr;         // 부트로더
  uint32_t boot_size;
  uint32_t firm_addr;         // TAG 시작 (0x0801_8000)
  uint32_t firm_vec_addr;     // 앱 벡터 시작 (0x0801_A000)
  uint32_t firm_size;         // TAG + 앱 영역
  uint32_t tag_size;
  uint32_t max_fw_size;       // 앱 최대
  uint32_t family_id;         // UF2 family (0x00C5C5C5)
  char     name[32];
  char     version[32];

  uint32_t cmd_ver;           // 여기부터 확장
  uint32_t boot2_addr;        // 없음 : 0
  uint32_t data_addr;         // 없음 : 0
  uint32_t data_size;
  uint32_t baud;              // USB CDC : 0
} __attribute__((packed)) boot_info_t;

typedef struct
{
  uint8_t  img_type;          // BootImgType_t
  uint8_t  rsv[3];
  uint32_t fw_size;
  uint32_t fw_crc;
  char     name[32];
  char     version[32];
} __attribute__((packed)) boot_version_t;


#ifdef __cplusplus
}
#endif

#endif

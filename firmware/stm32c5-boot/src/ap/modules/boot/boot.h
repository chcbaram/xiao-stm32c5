#ifndef BOOT_H_
#define BOOT_H_


#include "ap_def.h"


// 앱 영역 이미지 판정 단계 (FRDM-IMXRT1186 · N657X0 와 값이 같다. RAW 는 쓰지 않는다)
typedef enum
{
  BOOT_IMG_NONE = 0,
  BOOT_IMG_RAW,
  BOOT_IMG_VER,         // firm_ver_t 는 있지만 TAG 가 없거나 맞지 않는다
  BOOT_IMG_TAG,         // TAG · 이미지 CRC · firm_ver_t 까지 맞다 → 점프할 수 있다
} BootImgType_t;

// 외부 플래시 슬롯 (40 4절). 슬롯 = [TAG · 메타 · 표시 한 섹터][이미지]. 앱 영역 TAG 페이지도 같은 자리에 메타를 둔다
#define BOOT_SLOT_HDR_SIZE        0x1000          // QSPI 섹터 하나
#define BOOT_SLOT_META_OFFSET     0x20            // firm_tag_t 뒤 (내장 플래시 쿼드워드 경계)
#define BOOT_SLOT_CONFIRM_OFFSET  0x30            // 앱이 정상으로 떴다 (47). 지운 칸에 한 번 쓴다
#define BOOT_SLOT_INVALID_OFFSET  0x40            // 되돌릴 때 실패한 이미지를 버린다 (47)
#define BOOT_SLOT_MAGIC           0x534C4F54U     // "SLOT"
#define BOOT_SLOT_CONFIRM_MAGIC   0x434E464DU     // "CNFM"
#define BOOT_SLOT_INVALID_MAGIC   0x494E564CU     // "INVL"

typedef struct
{
  uint32_t magic;
  uint32_t seq;           // 받을 때마다 하나씩 는다. 0 = 모름 (UF2 · 직접 받기로 쓴 앱)
  uint32_t flags;         // 0xFFFFFFFF (예약)
  uint32_t crc;
} boot_slot_t;

typedef struct
{
  int8_t   index;         // -1 = 앱 영역
  uint32_t addr;
  bool     valid;
  bool     confirmed;
  uint32_t seq;
  uint32_t fw_size;
  uint32_t fw_crc;
} boot_slot_info_t;


uint16_t      bootUpdateFirm(void);       // 앱보다 새 슬롯을 앱 영역으로 옮긴다. OK · ERR_BOOT_xxx
uint16_t      bootRestoreFirm(void);      // 앱이 없을 때 가장 새 슬롯을 옮긴다
uint16_t      bootRollbackFirm(void);     // 앱보다 오래된 슬롯을 옮기고 실패한 슬롯을 버린다 (47)
BootImgType_t bootVerifyFirm(void);
uint16_t      bootJumpFirm(void);         // 앱 검사 → 점프. 성공하면 돌아오지 않는다. 돌아오면 ERR_BOOT_xxx
const char   *bootImgStr(BootImgType_t img);
bool          bootGetTag(firm_tag_t *p_tag);
bool          bootGetVer(firm_ver_t *p_ver);
bool          bootWriteTag(uint32_t fw_size, uint16_t *p_crc);   // 내장 앱 CRC 를 계산해 TAG 를 쓴다 (직접 받기, 43)

uint32_t      bootGetSlotAddr(uint8_t index);
bool          bootGetSlotInfo(uint8_t index, boot_slot_info_t *p_info);   // 이미지가 맞으면 true
bool          bootGetFirmInfo(boot_slot_info_t *p_info);
int8_t        bootGetFirmSlot(void);      // 지금 앱과 같은 이미지가 든 슬롯 (머리만 본다). 없으면 -1
bool          bootIsFirmConfirmed(void);  // 슬롯에 없는 앱(UF2 · 예비 경로)은 확인된 것으로 본다
int8_t        bootGetPendingSlot(void);   // 앱보다 새 슬롯. 없으면 -1
int8_t        bootGetNewestSlot(void);    // 맞는 슬롯 중 가장 새것. 없으면 -1
int8_t        bootGetRollbackSlot(void);  // 앱보다 오래된 슬롯 (확인된 것 먼저). 없으면 -1
uint32_t      bootGetNextSeq(void);
bool          bootCalcCrc(uint32_t addr, uint32_t length, uint16_t *p_crc);


#endif

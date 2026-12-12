#ifndef BOOT_H_
#define BOOT_H_


#include "ap_def.h"


// 외부 플래시 슬롯 (40 4절). 슬롯 = [TAG · 메타 한 섹터][이미지]. 앱 영역 TAG 페이지도 같은 자리에 메타를 둔다
#define BOOT_SLOT_HDR_SIZE      0x1000          // QSPI 섹터 하나
#define BOOT_SLOT_META_OFFSET   0x20            // firm_tag_t 뒤 (내장 플래시 쿼드워드 경계)
#define BOOT_SLOT_MAGIC         0x534C4F54U     // "SLOT"

typedef struct
{
  uint32_t magic;
  uint32_t seq;           // 받을 때마다 하나씩 는다. 0 = 모름 (UF2 · 직접 받기로 쓴 앱)
  uint32_t flags;         // 0xFFFFFFFF. 47 의 확인 표시 자리
  uint32_t crc;
} boot_slot_t;

typedef struct
{
  int8_t   index;         // -1 = 앱 영역
  uint32_t addr;
  bool     valid;
  uint32_t seq;
  uint32_t fw_size;
  uint32_t fw_crc;
} boot_slot_info_t;


int8_t        bootGetWriteSlot(void);
uint16_t      bootCommitSlot(uint8_t index, uint32_t fw_size, uint16_t *p_crc);   // 메타 → TAG. OK · ERR_BOOT_xxx

uint32_t      bootGetSlotAddr(uint8_t index);
bool          bootGetSlotInfo(uint8_t index, boot_slot_info_t *p_info);   // 이미지가 맞으면 true
bool          bootGetFirmInfo(boot_slot_info_t *p_info);
int8_t        bootGetPendingSlot(void);   // 앱보다 새 슬롯. 없으면 -1
int8_t        bootGetNewestSlot(void);    // 맞는 슬롯 중 가장 새것. 없으면 -1
uint32_t      bootGetNextSeq(void);
bool          bootCalcCrc(uint32_t addr, uint32_t length, uint16_t *p_crc);


#endif

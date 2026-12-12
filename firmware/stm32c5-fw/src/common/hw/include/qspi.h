#ifndef QSPI_H_
#define QSPI_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "hw_def.h"


#ifdef _USE_HW_QSPI


#define QSPI_FLASH_SIZE         (16U * 1024U * 1024U)
#define QSPI_PAGE_SIZE          256U
#define QSPI_SECTOR_SIZE        (4U * 1024U)
#define QSPI_BLOCK_SIZE         (64U * 1024U)
#define QSPI_MMAP_ADDR          0x90000000U     // 메모리 맵 모드에서 읽히는 주소


typedef struct
{
  uint8_t  jedec_id[3];   // 제조사, 메모리 종류, 용량
  uint8_t  sr[3];         // 상태 레지스터 1 · 2 · 3
  bool     quad;          // QE = 1 이라 4 선으로 읽고 쓴다
  uint32_t clk_hz;        // CLK 핀 주파수
} qspi_info_t;


bool qspiInit(void);
bool qspiIsInit(void);
bool qspiGetInfo(qspi_info_t *p_info);

// addr 은 플래시 안의 오프셋 (0 ~ 16 MB)
bool qspiRead(uint32_t addr, uint8_t *p_data, uint32_t length);
bool qspiWrite(uint32_t addr, const uint8_t *p_data, uint32_t length);   // 지운 곳에만. 페이지 경계를 나눠 쓴다
bool qspiErase(uint32_t addr, uint32_t length);                          // 4 KB 단위. 64 KB 정렬 부분은 블록 지우기
bool qspiEraseBlock(uint32_t block_addr);                                // 64 KB 하나. block_addr 이 든 블록
bool qspiEraseSector(uint32_t sector_addr);                              // 4 KB 하나. sector_addr 이 든 섹터

bool qspiEnableMemoryMapped(bool enable);   // 켜면 0x9000_0000 에서 읽힌다. 켠 동안 다른 명령은 거부
bool qspiIsMemoryMapped(void);

uint32_t qspiGetAddr(void);     // 메모리 맵 주소 (QSPI_MMAP_ADDR)
uint32_t qspiGetLength(void);   // 플래시 크기 (QSPI_FLASH_SIZE)


#endif


#ifdef __cplusplus
}
#endif

#endif

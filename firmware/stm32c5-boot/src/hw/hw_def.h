#ifndef HW_DEF_H_
#define HW_DEF_H_



#include "bsp.h"
#include "assert_def.h"


/*
 * 부트로더 (41 ~) — 앱과 독립된 프로젝트. 드라이버는 앱에서 복사해 왔다 (41 1절).
 * RTOS 는 켜지 않는다 (_USE_HW_RTOS 없음).
 */
#define _DEF_FIRMWATRE_VERSION    "B261212R5"
#define _DEF_BOARD_NAME           "XIAO-C5-BOOT"


#define _USE_HW_HW_INFO


//-- 내장 플래시 파티션 (02 2절, 40 2절)
//
#define FLASH_ADDR_BOOT           0x08008000U     // 부트로더 64 KB
#define FLASH_SIZE_BOOT           0x00010000U
#define FLASH_ADDR_TAG            0x08018000U     // TAG 페이지 8 KB (firm_tag_t)
#define FLASH_SIZE_TAG            0x00002000U
#define FLASH_ADDR_FIRM           0x0801A000U     // 앱: 벡터 1 KB · +0x400 firm_ver_t · 코드
#define FLASH_SIZE_FIRM           (0x080FC000U - FLASH_ADDR_FIRM)   // 저장 영역(0x080F_C000) 앞까지 904 KB
#define FLASH_SIZE_VEC            0x00000400U     // 앱 벡터 테이블 자리 (firm_ver_t 는 그 뒤)

#define _USE_HW_LED
#define      HW_LED_MAX_CH          1     // USER_LED (PB12, active-low)

//-- reset (24) — 앱과 같은 백업 레지스터
//
#define _USE_HW_RESET
#define      HW_RESET_BKP_MAGIC     28
#define      HW_RESET_BKP_REASON    29
#define      HW_RESET_BKP_BOOT_MODE 30
#define      HW_RESET_BKP_COUNT     31

//-- 내장 플래시 (25) — 자기 자신(0x0800_8000 ~)과 TinyUF2 는 드라이버가 거부한다
//
#define _USE_HW_FLASH

//-- 외부 QSPI 플래시 (30)
//
#define _USE_HW_QSPI

#define _USE_HW_SWTIMER
#define      HW_SWTIMER_MAX_CH      4


//-- USB 컴포짓 CDC × 2 — 앱과 같은 구성. 제품 이름만 다르다
//
#define _USE_HW_USB
#define      HW_USB_PRODUCT_STR     "XIAO-C5-BOOT"
#define _USE_HW_CDC
#define      HW_CDC_MAX_CH          2
#define      HW_CDC_CH_CLI          0     // CDC 0 : CLI
#define      HW_CDC_CH_DATA         1     // CDC 1 : 로그 · 패킷 (43 다운로드)

#define _USE_HW_UART
#define      HW_UART_MAX_CH         2
#define      HW_UART_CH_CLI         _DEF_UART1
#define      HW_UART_CH_DATA        _DEF_UART2


#define _USE_HW_CLI
#define      HW_CLI_CMD_LIST_MAX    24
#define      HW_CLI_CMD_NAME_MAX    16
#define      HW_CLI_LINE_HIS_MAX    4
#define      HW_CLI_LINE_BUF_MAX    64
#define      HW_CLI_USE_FLOAT       0     // getFloat 를 뺀다 (strtof 약 8 KB)

#define _USE_HW_LOG
#define      HW_LOG_CH              HW_UART_CH_DATA
#define      HW_LOG_BOOT_BUF_MAX    1024
#define      HW_LOG_LIST_BUF_MAX    1024
#define      HW_LOG_PEND_BUF_MAX    2048


//-- CLI
//
#define _USE_CLI_HW_LOG             1
#define _USE_CLI_HW_USB             1
#define _USE_CLI_HW_UART            0
#define _USE_CLI_HW_MODULE          1
#define _USE_CLI_HW_RESET           1
#define _USE_CLI_HW_FLASH           1
#define _USE_CLI_HW_QSPI            1
#define _USE_CLI_HW_BOOT            1


#endif

#ifndef HW_DEF_H_
#define HW_DEF_H_



#include "bsp.h"
#include "assert_def.h"


/*
 * 부트로더 (41) — 앱(stm32c5-fw)의 드라이버를 경로로 가져와 여기서 켤 것만 고른다 (12 4절).
 * RTOS 는 켜지 않는다 (_USE_HW_RTOS 없음). 드라이버는 RTOS 없이도 컴파일되게 되어 있다.
 */
#define _DEF_FIRMWATRE_VERSION    "B261212R1"
#define _DEF_BOARD_NAME           "XIAO-C5-BOOT"


#define _USE_HW_HW_INFO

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


#endif

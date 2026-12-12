#ifndef HW_DEF_H_
#define HW_DEF_H_


#include "bsp.h"
#include "assert_def.h"


/*
 * 부트로더 (41 ~) — 앱과 독립된 프로젝트. 드라이버는 앱에서 복사해 왔다 (41 1절).
 * RTOS 는 켜지 않는다 (_USE_HW_RTOS 없음).
 */
#define _DEF_FIRMWATRE_VERSION    "B261212R14"
#define _DEF_BOARD_NAME           "XIAO-C5-BOOT"
#define _DEF_UF2_FAMILY_ID        0x00C5C5C5U
#define _DEF_DEV_MODE             HW_DEV_MODE_BOOT


#define _USE_HW_INFO
#define _USE_HW_FLASH
#define _USE_HW_QSPI

#define _USE_HW_LED
#define      HW_LED_MAX_CH          1                 // USER_LED (PB12, active-low)

#define _USE_HW_RTC
#define      HW_RTC_RESET_MAGIC     2                 // TAMP 백업 레지스터 번호. 앱과 같아야 한다
#define      HW_RTC_BOOT_MODE       3
#define      HW_RTC_RESET_BITS      4
#define      HW_RTC_RESET_CNT       5
#define      HW_RTC_BOOT_TRY        6
#define      HW_RTC_FAULT_CNT       7

#define _USE_HW_RESET
#define      HW_BOOT_TRY_MAX        3                 // 확인 전 앱이 이만큼 못 뜨면 되돌린다 (47)
#define      HW_BOOT_FAULT_MAX      3                 // 확인된 앱이 폴트로 이만큼 거푸 리셋되면 부트로더에 머문다

#define _USE_HW_SWTIMER
#define      HW_SWTIMER_MAX_CH      4

#define _USE_HW_USB
#define      HW_USB_PRODUCT_STR     "XIAO-C5-BOOT"
#define _USE_HW_CDC
#define      HW_CDC_MAX_CH          2
#define      HW_CDC_CH_CLI          0                 // CDC 0 : CLI
#define      HW_CDC_CH_DATA         1                 // CDC 1 : 로그 · 패킷

#define _USE_HW_UART
#define      HW_UART_MAX_CH         2
#define      HW_UART_CH_CLI         _DEF_UART1        // → CDC 0
#define      HW_UART_CH_DATA        _DEF_UART2        // → CDC 1

#define _USE_HW_CLI
#define      HW_CLI_CMD_LIST_MAX    24
#define      HW_CLI_CMD_NAME_MAX    16
#define      HW_CLI_LINE_HIS_MAX    4
#define      HW_CLI_LINE_BUF_MAX    64
#define      HW_CLI_USE_FLOAT       0                 // getFloat 를 뺀다 (strtof 약 8 KB)

#define _USE_HW_LOG
#define      HW_LOG_CH              HW_UART_CH_DATA
#define      HW_LOG_BOOT_BUF_MAX    1024
#define      HW_LOG_LIST_BUF_MAX    1024
#define      HW_LOG_PEND_BUF_MAX    2048

#define _USE_HW_CMD
#define      HW_CMD_UART_CH         HW_UART_CH_DATA
#define      HW_CMD_MAX_DATA_LENGTH 1024              // FW_WRITE [offset 4][data 1008]


//-- Flash Layout (02 2절, 40 2절, 42)
//   부트로더(stm32c5-boot)와 앱(stm32c5-fw)의 hw_def.h 에서 반드시 같게 둔다
//
#define FLASH_ADDR_BOOT             0x08008000U
#define FLASH_SIZE_BOOT             (64*1024)
#define FLASH_ADDR_TAG              0x08018000U
#define FLASH_SIZE_TAG              (8*1024)
#define FLASH_ADDR_FIRM             0x0801A000U
#define FLASH_SIZE_FIRM             (904*1024)
#define FLASH_SIZE_VEC              (1*1024)
#define FLASH_ADDR_SLOT0            0x90010000U     // QSPI 0x01_0000
#define FLASH_ADDR_SLOT1            0x90110000U     // QSPI 0x11_0000
#define FLASH_SIZE_SLOT             (1024*1024)
#define FLASH_SLOT_MAX              2


//-- CLI
//
#define _USE_CLI_HW_INFO            1
#define _USE_CLI_HW_FLASH           1
#define _USE_CLI_HW_QSPI            1
#define _USE_CLI_HW_RTC             1
#define _USE_CLI_HW_RESET           1
#define _USE_CLI_HW_USB             1
#define _USE_CLI_HW_UART            1
#define _USE_CLI_HW_LOG             1
#define _USE_CLI_HW_MODULE          1
#define _USE_CLI_HW_BOOT            1
#define _USE_CLI_HW_CMD             1


#endif

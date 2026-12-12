#ifndef HW_DEF_H_
#define HW_DEF_H_


#include "bsp.h"
#include "assert_def.h"


#define _DEF_FIRMWATRE_VERSION    "V261212R25"
#define _DEF_BOARD_NAME           "XIAO-C5-FW"
#define _DEF_UF2_FAMILY_ID        0x00C5C5C5U
#define _DEF_DEV_MODE             HW_DEV_MODE_APP


#define _HW_DEF_THREAD_MAIN_PRI         osPriorityNormal
#define _HW_DEF_THREAD_MAIN_STACK       (2*1024)
#define _HW_DEF_THREAD_CLI_PRI          osPriorityNormal
#define _HW_DEF_THREAD_CLI_STACK        (4*1024)
#define _HW_DEF_THREAD_USB_PRI          osPriorityAboveNormal
#define _HW_DEF_THREAD_USB_STACK        (2*1024)
#define _HW_DEF_THREAD_LOG_PRI          osPriorityBelowNormal
#define _HW_DEF_THREAD_LOG_STACK        (1536)
#define _HW_DEF_THREAD_BUTTON_PRI       osPriorityNormal
#define _HW_DEF_THREAD_BUTTON_STACK     (1*1024)
#define _HW_DEF_THREAD_CMD_PRI          osPriorityNormal
#define _HW_DEF_THREAD_CMD_STACK        (1536)


#define _USE_HW_RTOS
#define _USE_HW_INFO
#define _USE_HW_FAULT
#define _USE_HW_FLASH
#define _USE_HW_QSPI
#define _USE_HW_UPD

#define _USE_HW_THREAD
#define      HW_THREAD_MAX_CNT      16

#define _USE_HW_LED
#define      HW_LED_MAX_CH          1                 // USER_LED (PB12, active-low)

#define _USE_HW_RESET
#define      HW_RESET_BKP_MAGIC     28                // TAMP 백업 레지스터 번호 (부트로더와 같다)
#define      HW_RESET_BKP_REASON    29
#define      HW_RESET_BKP_BOOT_MODE 30
#define      HW_RESET_BKP_COUNT     31

#define _USE_HW_BUTTON
#define      HW_BUTTON_MAX_CH       1

#define _USE_HW_SWTIMER
#define      HW_SWTIMER_MAX_CH      8

#define _USE_HW_USB
#define _USE_HW_CDC
#define      HW_CDC_MAX_CH          2
#define      HW_CDC_CH_CLI          0                 // CDC 0 : CLI
#define      HW_CDC_CH_DATA         1                 // CDC 1 : 로그 · 패킷

#define _USE_HW_UART
#define      HW_UART_MAX_CH         2
#define      HW_UART_CH_CLI         _DEF_UART1        // → CDC 0
#define      HW_UART_CH_DATA        _DEF_UART2        // → CDC 1

#define _USE_HW_CLI
#define      HW_CLI_CMD_LIST_MAX    32
#define      HW_CLI_CMD_NAME_MAX    16
#define      HW_CLI_LINE_HIS_MAX    8
#define      HW_CLI_LINE_BUF_MAX    64

#define _USE_HW_CLI_GUI
#define      HW_CLI_GUI_WIDTH       80
#define      HW_CLI_GUI_HEIGHT      24

#define _USE_HW_LOG
#define      HW_LOG_CH              HW_UART_CH_DATA
#define      HW_LOG_BOOT_BUF_MAX    2048
#define      HW_LOG_LIST_BUF_MAX    4096
#define      HW_LOG_PEND_BUF_MAX    4096

#define _USE_HW_CMD
#define      HW_CMD_UART_CH         HW_UART_CH_DATA
#define      HW_CMD_MAX_DATA_LENGTH 1024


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
#define FLASH_ADDR_UPDATE           0x90010000U     // QSPI 0x01_0000
#define FLASH_ADDR_BACKUP           0x90110000U     // QSPI 0x11_0000
#define FLASH_SIZE_UPDATE           (1024*1024)


//-- CLI
//
#define _USE_CLI_HW_INFO            1
#define _USE_CLI_HW_FAULT           1
#define _USE_CLI_HW_FLASH           1
#define _USE_CLI_HW_QSPI            1
#define _USE_CLI_HW_UPD             1
#define _USE_CLI_HW_THREAD          1
#define _USE_CLI_HW_RESET           1
#define _USE_CLI_HW_BUTTON          1
#define _USE_CLI_HW_USB             1
#define _USE_CLI_HW_UART            1
#define _USE_CLI_HW_LOG             1
#define _USE_CLI_HW_MODULE          1
#define _USE_CLI_HW_CMD             1


typedef enum
{
  BTN_USER,               // K2 BOOT (PH2-BOOT0), 누르면 High

  BUTTON_PIN_MAX
} ButtonPinName_t;

#endif

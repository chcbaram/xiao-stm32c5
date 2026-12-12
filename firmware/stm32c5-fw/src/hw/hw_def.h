#ifndef HW_DEF_H_
#define HW_DEF_H_


#include "bsp.h"
#include "assert_def.h"


#define _DEF_FIRMWATRE_VERSION    "V261213R52"
#define _DEF_BOARD_NAME           "XIAO-C5-FW"
#define _DEF_BOARD_MODEL          "XIAO-STM32C5"   // DEV_INFO.model (61 4절)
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
#define _HW_DEF_THREAD_IMU_PRI          osPriorityAboveNormal   // INT1 마다 깨어 바로 읽는다 (64, FIFO 면 약 10 ms 마다)
#define _HW_DEF_THREAD_IMU_STACK        (1*1024)
#define _HW_DEF_THREAD_CAN_PRI          osPriorityAboveNormal   // 받으면(수신 인터럽트) 또는 1 ms 마다 (README 14)
#define _HW_DEF_THREAD_CAN_STACK        (1536)


#define _USE_HW_RTOS
#define _USE_HW_INFO
#define _USE_HW_FAULT
#define _USE_HW_FLASH
#define _USE_HW_QSPI

#define _USE_HW_WDG
#define      HW_WDG_TIMEOUT_MS      4000              // 최대 4095. 메인 루프가 QSPI 블록 지우기 하나(최대 2 s)를 기다릴 수 있다

#define _USE_HW_THREAD
#define      HW_THREAD_MAX_CNT      16

#define _USE_HW_LED
#define      HW_LED_MAX_CH          1                 // USER_LED (PB12, active-low)

#define _USE_HW_RTC
#define      HW_RTC_RESET_MAGIC     2                 // TAMP 백업 레지스터 번호. 앱과 같아야 한다
#define      HW_RTC_BOOT_MODE       3
#define      HW_RTC_RESET_BITS      4
#define      HW_RTC_RESET_CNT       5
#define      HW_RTC_BOOT_TRY        6
#define      HW_RTC_FAULT_CNT       7
#define      HW_RTC_CALENDAR                          // 달력은 앱만 (부트로더는 백업 레지스터만)

#define _USE_HW_RESET
#define      HW_BOOT_TRY_MAX        3                 // 확인 전 앱이 이만큼 못 뜨면 되돌린다 (47)
#define      HW_BOOT_FAULT_MAX      3                 // 확인된 앱이 폴트로 이만큼 거푸 리셋되면 부트로더에 머문다
#define      HW_BOOT_CONFIRM_MS     10000             // USB 가 붙고 이만큼 살아 있으면 확인
#define      HW_BOOT_CONFIRM_NO_USB_MS 60000          // USB 가 안 붙어도 이만큼이면 확인 (배터리로만 쓸 때)

#define _USE_HW_BUTTON
#define      HW_BUTTON_MAX_CH       1

#define _USE_HW_I2C
#define      HW_I2C_MAX_CH          1
#define      HW_I2C_CH_IMU          _DEF_I2C1         // I2C2 주변장치 (PB3 SCL · PB4 SDA)
#define      HW_I2C_DMA             1                 // 1: 스케줄러가 돈 뒤 읽기는 DMA, 끝날 때까지 스레드가 블록 (64-3). 0: 폴링

#define _USE_HW_IMU
#define      HW_IMU_FIFO            1                 // 1: 스트림을 칩 FIFO 로 묶어 읽는다 (64-3). 0: INT1 마다 14 B (64-1)
#define _USE_HW_LSM6DS3TR                             // IMU 칩 (I2C2 0x6A, INT1 PC13)
#define _USE_HW_HEATER                                // IMU 히터 (PA8, 켜고 끄기만. PWM 은 34)

#define _USE_HW_GPIO                                  // 이름 붙은 GPIO (CAN_STB, 32)
#define      HW_GPIO_MAX_CH         GPIO_PIN_MAX

#define _USE_HW_CAN                                   // FDCAN2 + TCAN3403 (PB5 RX · PB13 TX, STB 는 gpio CAN_STB, 32)
#define      HW_CAN_MAX_CH          1
#define      HW_CAN_MSG_RX_BUF_MAX  32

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
#define FLASH_ADDR_SLOT0            0x90010000U     // QSPI 0x01_0000
#define FLASH_ADDR_SLOT1            0x90110000U     // QSPI 0x11_0000
#define FLASH_SIZE_SLOT             (1024*1024)
#define FLASH_SLOT_MAX              2


//-- CLI
//
#define _USE_CLI_HW_INFO            1
#define _USE_CLI_HW_FAULT           1
#define _USE_CLI_HW_WDG             1
#define _USE_CLI_HW_ASSERT          1
#define _USE_CLI_HW_FLASH           1
#define _USE_CLI_HW_QSPI            1
#define _USE_CLI_HW_THREAD          1
#define _USE_CLI_HW_RTC             1
#define _USE_CLI_HW_RESET           1
#define _USE_CLI_HW_BUTTON          1
#define _USE_CLI_HW_I2C             1
#define _USE_CLI_HW_IMU             1
#define _USE_CLI_HW_LSM6DS3TR       1
#define _USE_CLI_HW_HEATER          1
#define _USE_CLI_HW_GPIO            1
#define _USE_CLI_HW_CAN             1
#define _USE_CLI_HW_USB             1
#define _USE_CLI_HW_UART            1
#define _USE_CLI_HW_LOG             1


typedef enum
{
  BTN_USER,               // K2 BOOT (PH2-BOOT0), 누르면 High

  BUTTON_PIN_MAX
} ButtonPinName_t;

typedef enum
{
  CAN_STB,                // TCAN3403 STB (PB14), on = High = 대기. 기본 off (동작)

  GPIO_PIN_MAX
} GpioPinName_t;

#endif

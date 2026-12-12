#ifndef HW_DEF_H_
#define HW_DEF_H_



#include "bsp.h"
#include "assert_def.h"


#define _DEF_FIRMWATRE_VERSION    "V261212R15"
#define _DEF_BOARD_NAME           "XIAO-C5-FW"



//-- RTOS (26)
//
#define _USE_HW_RTOS
#include "rtos.h"      // bsp.h 가 아니라 여기서 — 부트로더(RTOS 없음)가 bsp 를 같이 쓴다 (41)

#define _USE_HW_THREAD
#define      HW_THREAD_MAX_CNT          16

#define _HW_DEF_THREAD_MAIN_PRI         osPriorityNormal
#define _HW_DEF_THREAD_MAIN_STACK       (2*1024)
#define _HW_DEF_THREAD_CLI_PRI          osPriorityNormal
#define _HW_DEF_THREAD_CLI_STACK        (4*1024)
/* USB(tud_task)는 이벤트 큐에서 블로킹하다가 이벤트가 오면 CLI 스레드를 선점해야
   처리량이 나온다. 그래서 CLI 보다 높게 둔다 (NUCLEO 와 같다). */
#define _HW_DEF_THREAD_USB_PRI          osPriorityAboveNormal
#define _HW_DEF_THREAD_USB_STACK        (2*1024)
/* 로그는 다른 일을 밀어내지 않게 낮게 둔다. 쌓아 두었다가 한가할 때 보낸다 */
#define _HW_DEF_THREAD_LOG_PRI          osPriorityBelowNormal
#define _HW_DEF_THREAD_LOG_STACK        (1536)
#define _HW_DEF_THREAD_BUTTON_PRI       osPriorityNormal
#define _HW_DEF_THREAD_BUTTON_STACK     (1*1024)


#define _USE_HW_HW_INFO

#define _USE_HW_LED
#define      HW_LED_MAX_CH          1     // USER_LED (PB12, active-low)

//-- reset · 폴트 기록 (24)
//
#define _USE_HW_RESET
#define      HW_RESET_BKP_MAGIC     28    // TAMP 백업 레지스터 번호. TinyUF2 가 낮은 번호를 쓸 수 있어 위쪽을 쓴다
#define      HW_RESET_BKP_REASON    29    // 우리가 리셋하기 전에 남기는 원인 비트
#define      HW_RESET_BKP_BOOT_MODE 30    // 부트로더(41)에게 넘기는 모드
#define      HW_RESET_BKP_COUNT     31    // 전원 인가 뒤 부팅 횟수

#define _USE_HW_FAULT

//-- 내장 플래시 (25)
//
#define _USE_HW_FLASH

//-- 외부 QSPI 플래시 PY25Q128HA 16 MB (30)
//
#define _USE_HW_QSPI

//-- 버튼 · swtimer (23)
//
#define _USE_HW_BUTTON
#define      HW_BUTTON_MAX_CH       1

typedef enum
{
  BTN_USER,               // K2 BOOT (PH2-BOOT0), 누르면 High

  BUTTON_PIN_MAX
} ButtonPinName_t;

#define _USE_HW_SWTIMER
#define      HW_SWTIMER_MAX_CH      8


//-- USB 컴포짓 CDC × 2 (22)
//
#define _USE_HW_USB
#define _USE_HW_CDC
#define      HW_CDC_MAX_CH          2
#define      HW_CDC_CH_CLI          0     // CDC 0 "XIAO-C5 CLI"  : CLI 전용 (로그를 섞지 않는다)
#define      HW_CDC_CH_DATA         1     // CDC 1 "XIAO-C5 DATA" : 로그 · 패킷 (61-device-protocol.md)

#define _USE_HW_UART
#define      HW_UART_MAX_CH         2
#define      HW_UART_CH_CLI         _DEF_UART1   // 가상 채널 → CDC 0
#define      HW_UART_CH_DATA        _DEF_UART2   // 가상 채널 → CDC 1


#define _USE_HW_CLI
#define      HW_CLI_CMD_LIST_MAX    32
#define      HW_CLI_CMD_NAME_MAX    16
#define      HW_CLI_LINE_HIS_MAX    8
#define      HW_CLI_LINE_BUF_MAX    64

#define _USE_HW_CLI_GUI
#define      HW_CLI_GUI_WIDTH       80
#define      HW_CLI_GUI_HEIGHT      24

#define _USE_HW_LOG
#define      HW_LOG_CH              HW_UART_CH_DATA   // LOG 패킷으로 CDC 1 에
#define      HW_LOG_BOOT_BUF_MAX    2048
#define      HW_LOG_LIST_BUF_MAX    4096
#define      HW_LOG_PEND_BUF_MAX    4096              // CDC 1 이 열리기 전 · 보내기 전에 쌓아 둘 곳


//-- CLI
//
#define _USE_CLI_HW_LOG             1
#define _USE_CLI_HW_USB             1
#define _USE_CLI_HW_UART            0
#define _USE_CLI_HW_MODULE          1
#define _USE_CLI_HW_BUTTON          1
#define _USE_CLI_HW_RESET           1
#define _USE_CLI_HW_FAULT           1
#define _USE_CLI_HW_FLASH           1
#define _USE_CLI_HW_QSPI            1


#endif

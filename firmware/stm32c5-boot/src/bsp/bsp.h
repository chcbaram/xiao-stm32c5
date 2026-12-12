#ifndef BSP_H_
#define BSP_H_

#ifdef __cplusplus
extern "C" {
#endif


#include "def.h"
#include "stm32_hal.h"
#include "handoff.h"


typedef enum
{
  SYSTEM_OK                        = 0xEAEAEAEAU,        /* System initialization successfully       */
  SYSTEM_CLOCK_ERROR               = 0xA5A5A5A5U,        /* Error during clock initialization        */
  SYSTEM_PERIPHERAL_ERROR          = 0x6D6D6D6DU,        /* Error during peripherals initialization  */
} system_status_t;


// 클럭 상태 (로드맵 21). 콘솔이 생기면(22) CLI 로 찍는다.
typedef struct
{
  bool     hse_ok;          // HSE 48 MHz 크리스털이 떴다
  bool     lse_started;     // LSE 를 켰다 (준비는 bspLseIsReady 로 본다)
  uint32_t lse_ready_ms;    // LSE 가 준비된 때 (부팅 뒤 ms, 0 = 아직 · 이미 돌고 있었다)
  bool     lse_was_ready;   // 들어올 때 이미 돌고 있었다 (백업 도메인은 리셋을 넘는다)
  uint32_t ck48_src;        // USB 48 MHz 원천: HAL_RCC_CK48_CLK_SRC_*
  uint32_t sysclk_hz;
} bsp_clock_t;


// 로그. 22 에서 log 모듈이 대신한다. 그 전에는 아무것도 하지 않는다 (bsp.c 의 약한 함수)
void logPrintf(const char *fmt, ...);

bool bspInit(void);
const bsp_clock_t *bspGetClock(void);
bool bspLseIsReady(void);

void delay(uint32_t time_ms);
void delayUs(uint32_t delay_us);
uint32_t millis(void);
uint32_t micros(void);

void bspJumpToApp(uint32_t vector_addr);   // 돌아오지 않는다 (42)

void Error_Handler(void);


#ifdef __cplusplus
}
#endif

#endif

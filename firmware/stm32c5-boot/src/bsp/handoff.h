#ifndef HANDOFF_H_
#define HANDOFF_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>


#define HANDOFF_MAGIC     0x484E4446U   // "HNDF"


// TinyUF2(또는 부트로더)가 우리 Reset_Handler 로 넘겨줄 때의 상태.
// Reset_Handler 첫머리에서 아무것도 바꾸기 전에 기록한다. NO_INIT 에 있으므로
// C 런타임 초기화(.data/.bss)에 지워지지 않는다. 22 에서 CLI 로 출력한다.
//
typedef struct
{
  uint32_t magic;
  uint32_t boot_count;      // magic 이 맞으면 1 씩 증가 (RAM 이 리셋을 넘어 살아남는지 보는 첫 단서)

  uint32_t vtor;            // SCB->VTOR
  uint32_t msp;             // 들어올 때의 MSP
  uint32_t control;
  uint32_t primask;
  uint32_t basepri;

  uint32_t systick_ctrl;
  uint32_t systick_load;
  uint32_t nvic_iser[4];    // 켜져 있던 인터럽트
  uint32_t nvic_ispr[4];    // 걸려 있던 인터럽트
  uint32_t icsr;

  uint32_t rcc_cr1;
  uint32_t rcc_cr2;
  uint32_t rcc_cfgr1;       // SWS: 시스템 클럭 원천
  uint32_t rcc_cfgr2;
  uint32_t rcc_ahb1enr;
  uint32_t rcc_ahb2enr;
  uint32_t rcc_apb1lenr;
  uint32_t rcc_apb1henr;
  uint32_t rcc_apb2enr;
  uint32_t rcc_apb3enr;
  uint32_t rcc_ccipr1;
  uint32_t rcc_rsr;         // 리셋 원인 (TinyUF2 가 지웠을 수도 있다)

  uint32_t flash_acr;
  uint32_t icache_cr;
  uint32_t usb_cntr;        // USB 가 켜져 있었으면 의미가 있다
  uint32_t usb_bcdr;        // DPPU: D+ 풀업 (켜져 있으면 PC 가 장치를 본다)
} handoff_t;


extern volatile handoff_t handoff;


#ifdef __cplusplus
}
#endif

#endif

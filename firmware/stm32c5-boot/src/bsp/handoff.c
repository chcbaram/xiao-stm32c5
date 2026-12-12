/*
 * TinyUF2 → 앱 넘겨받기
 *
 * 리셋 직후가 아니라 TinyUF2 가 점프해서 들어온다. TinyUF2 가 클럭 · SysTick ·
 * 인터럽트 · USB 를 어떻게 남기고 오는지 모르므로(로드맵 20 에서 처음 확인),
 * 시작 코드(startup_stm32c5a3xx.c)의 약한 Reset_Handler 를 이것으로 대신한다.
 *
 *   1. MSP 를 우리 스택 꼭대기로 (TinyUF2 가 바꿔 놓지 않았을 수도 있다)
 *   2. 들어온 상태를 handoff 에 기록 (아무것도 바꾸기 전에)
 *   3. 인터럽트 · SysTick · USB · ICACHE 를 정리
 *   4. 원래 시작 코드가 하던 일: PSP · 스택 한계, SystemInit, .data/.bss, main
 */
#include "stm32c5xx.h"
#include <string.h>
#include "handoff.h"


extern uint32_t __StackTop;
extern uint32_t __StackLimit;
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss;

extern void SystemInit(void);
extern void __libc_init_array(void);
extern int  main(void);


volatile handoff_t handoff __attribute__((section(".noinit")));

static void handoffCapture(void);
static void handoffCleanup(void);
__attribute__((noreturn, used)) void resetMain(void);




__attribute__((naked, noreturn)) void Reset_Handler(void)
{
  __asm volatile(
    "mov   r0, #0          \n"
    "msr   msplim, r0      \n"   // 앞 단계가 남긴 스택 한계를 먼저 푼다
    "mrs   r1, msp         \n"   // 들어올 때의 MSP 는 r1 로 넘겨 기록한다
    "movw  r0, #:lower16:__StackTop \n"
    "movt  r0, #:upper16:__StackTop \n"
    "msr   msp, r0         \n"
    "mov   r0, r1          \n"
    "b     resetEntry      \n"
  );
}

__attribute__((noreturn, used)) void resetEntry(uint32_t msp_in)
{
  handoffCapture();
  handoff.msp = msp_in;
  handoffCleanup();
  resetMain();
}

void resetMain(void)
{
  __set_PSP((uint32_t)&__StackTop);
  __set_MSPLIM((uint32_t)&__StackLimit);
  __set_PSPLIM((uint32_t)&__StackLimit);

  SystemInit();   // FPU, VTOR = 우리 벡터 테이블

  memcpy(&_sdata, &_sidata, (uint32_t)((uint8_t *)&_edata - (uint8_t *)&_sdata));
  memset(&_sbss, 0, (uint32_t)((uint8_t *)&_ebss - (uint8_t *)&_sbss));

  __libc_init_array();

  __enable_irq();   // 정리할 때 꺼 둔 것을 되돌린다. 켜 둔 인터럽트는 없다
  main();

  while (1)
  {
  }
}

static void handoffCapture(void)
{
  if (handoff.magic == HANDOFF_MAGIC)
    handoff.boot_count++;
  else
    handoff.boot_count = 0;
  handoff.magic = HANDOFF_MAGIC;

  handoff.vtor    = SCB->VTOR;
  handoff.control = __get_CONTROL();
  handoff.primask = __get_PRIMASK();
  handoff.basepri = __get_BASEPRI();

  handoff.systick_ctrl = SysTick->CTRL;
  handoff.systick_load = SysTick->LOAD;
  for (int i = 0; i < 4; i++)
  {
    handoff.nvic_iser[i] = NVIC->ISER[i];
    handoff.nvic_ispr[i] = NVIC->ISPR[i];
  }
  handoff.icsr = SCB->ICSR;

  handoff.rcc_cr1      = RCC->CR1;
  handoff.rcc_cr2      = RCC->CR2;
  handoff.rcc_cfgr1    = RCC->CFGR1;
  handoff.rcc_cfgr2    = RCC->CFGR2;
  handoff.rcc_ahb1enr  = RCC->AHB1ENR;
  handoff.rcc_ahb2enr  = RCC->AHB2ENR;
  handoff.rcc_apb1lenr = RCC->APB1LENR;
  handoff.rcc_apb1henr = RCC->APB1HENR;
  handoff.rcc_apb2enr  = RCC->APB2ENR;
  handoff.rcc_apb3enr  = RCC->APB3ENR;
  handoff.rcc_ccipr1   = RCC->CCIPR1;
  handoff.rcc_rsr      = RCC->RSR;

  handoff.flash_acr = FLASH->ACR;
  handoff.icache_cr = ICACHE->CR;

  if (RCC->APB2ENR & RCC_APB2ENR_USBEN)
  {
    handoff.usb_cntr = USB_DRD_FS->CNTR;
    handoff.usb_bcdr = USB_DRD_FS->BCDR;
  }
  else
  {
    handoff.usb_cntr = 0xFFFFFFFFU;   // USB 클럭이 꺼져 있었다
    handoff.usb_bcdr = 0xFFFFFFFFU;
  }
}

static void handoffCleanup(void)
{
  __disable_irq();

  // SysTick: 앞 단계의 틱 인터럽트가 우리 HAL 틱을 건드리지 않게
  SysTick->CTRL = 0;
  SCB->ICSR     = SCB_ICSR_PENDSTCLR_Msk;

  // NVIC: 켜 둔 인터럽트를 모두 끄고 걸려 있던 것도 지운다.
  // 우리 벡터 테이블에는 처리기가 없어서 들어오면 Default_IRQHandler 에서 멈춘다.
  for (int i = 0; i < 4; i++)
  {
    NVIC->ICER[i] = 0xFFFFFFFFU;
    NVIC->ICPR[i] = 0xFFFFFFFFU;
  }

  // USB: TinyUF2 가 연결을 남겨 두면 PC 는 응답 없는 장치를 본다.
  // 블록 리셋으로 D+ 풀업을 끊는다. 22 에서 우리 USB 를 새로 올린다.
  if (RCC->APB2ENR & RCC_APB2ENR_USBEN)
  {
    RCC->APB2RSTR |= RCC_APB2RSTR_USBRST;
    RCC->APB2RSTR &= ~RCC_APB2RSTR_USBRST;
    RCC->APB2ENR  &= ~RCC_APB2ENR_USBEN;
  }

  // ICACHE: bspInit 이 HAL 로 다시 켠다 (켜진 채로 Start 하면 HAL 이 거부한다)
  if (ICACHE->CR & ICACHE_CR_EN)
  {
    ICACHE->CR &= ~ICACHE_CR_EN;
  }

  __DSB();
  __ISB();
}

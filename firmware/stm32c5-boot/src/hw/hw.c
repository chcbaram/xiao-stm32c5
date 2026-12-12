#include "hw.h"
#include "usb/usb.h"



extern uint32_t _fw_flash_begin;

volatile const firm_ver_t firm_ver __attribute__((section(".version"))) =
{
  .magic_number = VERSION_MAGIC_NUMBER,
  .version_str  = _DEF_FIRMWATRE_VERSION,
  .name_str     = _DEF_BOARD_NAME,
  .firm_addr    = (uint32_t)&_fw_flash_begin
};



bool hwInit(void)
{
  // 앱과 같은 순서. cli · log 를 맨 앞에 (드라이버 init 이 cliAdd · logPrintf 를 부른다)
  cliInit();
  logInit();

  logPrintf("\n\n[ Bootloader Begin... ]\n");
  logPrintf("Booting..Name \t\t: %s\n", _DEF_BOARD_NAME);
  logPrintf("Booting..Ver  \t\t: %s\n", _DEF_FIRMWATRE_VERSION);
  logPrintf("Booting..Clock\t\t: %d Mhz\n", (int)HAL_RCC_GetSYSCLKFreq() / 1000000);
  logPrintf("Booting..Handoff\t: boot_count %d, RSR 0x%08X\n", (int)handoff.boot_count, (int)handoff.rcc_rsr);

  resetInit();
  swtimerInit();
  uartInit();
  ledInit();
  flashInit();
  qspiInit();
  hwInfoInit();

  // USB 는 RTOS 가 없으므로 apMain 의 루프에서 usbUpdate() 로 돌린다
  usbInit();
  cdcInit();
  logOpen(HW_LOG_CH, 115200);

  return true;
}

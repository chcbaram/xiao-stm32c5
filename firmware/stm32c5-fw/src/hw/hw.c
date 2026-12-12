#include "hw.h"



extern uint32_t _fw_flash_begin;
extern uint32_t _fw_flash_size;

volatile const firm_ver_t firm_ver __attribute__((section(".version"))) =
{
  .magic_number = VERSION_MAGIC_NUMBER,
  .version_str  = _DEF_FIRMWATRE_VERSION,
  .name_str     = _DEF_BOARD_NAME,
  .firm_addr    = (uint32_t)&_fw_flash_begin,
  .firm_size    = (uint32_t)&_fw_flash_size
};



bool hwInit(void)
{
  // 드라이버마다 init 에서 cliAdd() · logPrintf() 를 부르므로 cli · log 를 맨 앞에 (NUCLEO · FRDM 과 같다)
  cliInit();
  logInit();

  logPrintf("\n\n[ Firmware Begin... ]\n");
  logPrintf("Booting..Name \t\t: %s\n", _DEF_BOARD_NAME);
  logPrintf("Booting..Ver  \t\t: %s\n", _DEF_FIRMWATRE_VERSION);
  logPrintf("Booting..Clock\t\t: %d Mhz\n", (int)HAL_RCC_GetSYSCLKFreq() / 1000000);
  logPrintf("Booting..Handoff\t: boot_count %d, RSR 0x%08X\n", (int)handoff.boot_count, (int)handoff.rcc_rsr);

  resetInit();      // 리셋 원인 (백업 레지스터)
  faultInit();      // 지난 폴트 기록 (NO_INIT)
  threadInit();
  swtimerInit();
  uartInit();
  ledInit();
  flashInit();
  qspiInit();
  buttonInit();     // threadCreate() 를 쓰므로 threadInit() 뒤
  hwInfoInit();

  return true;
}

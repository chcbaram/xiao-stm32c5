#include "hw.h"



extern uint32_t _fw_flash_begin;
extern uint32_t _fw_flash_size;

volatile const firm_ver_t firm_ver __attribute__((used, section(".version"))) =
{
  .magic_number = VERSION_MAGIC_NUMBER,
  .version_str  = _DEF_FIRMWATRE_VERSION,
  .name_str     = _DEF_BOARD_NAME,
  .firm_addr    = (uint32_t)&_fw_flash_begin,
  .firm_size    = (uint32_t)&_fw_flash_size
};



bool hwInit(void)
{
  cliInit();
  logInit();

  logPrintf("\n\n[ Firmware Begin... ]\n");
  logPrintf("Booting..Name \t\t: %s\n", _DEF_BOARD_NAME);
  logPrintf("Booting..Ver  \t\t: %s\n", _DEF_FIRMWATRE_VERSION);
  logPrintf("Booting..Clock\t\t: %d Mhz\n", (int)HAL_RCC_GetSYSCLKFreq() / 1000000);
  logPrintf("Booting..Handoff\t: boot_count %d, RSR 0x%08X\n", (int)handoff.boot_count, (int)handoff.rcc_rsr);

  resetInit();
  faultInit();
  threadInit();
  swtimerInit();
  uartInit();
  ledInit();
  flashInit();
  qspiInit();
  updInit();
  buttonInit();
  hwInfoInit();

  return true;
}

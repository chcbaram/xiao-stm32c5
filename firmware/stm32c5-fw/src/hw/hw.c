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
  ledInit();

  logPrintf("\r\n[ Firmware Begin... ]\r\n");
  logPrintf("Booting..Name \t\t: %s\r\n", _DEF_BOARD_NAME);
  logPrintf("Booting..Ver  \t\t: %s\r\n", _DEF_FIRMWATRE_VERSION);
  logPrintf("Booting..Clock\t\t: %d Mhz\r\n", (int)HAL_RCC_GetSYSCLKFreq() / 1000000);
  logPrintf("Booting..Date \t\t: %s\r\n", __DATE__);
  logPrintf("Booting..Time \t\t: %s\r\n", __TIME__);
  logPrintf("Booting..Addr \t\t: 0x%X\r\n", (unsigned int)&_fw_flash_begin);
  logPrintf("Booting..Handoff\t: boot_count %d, RSR 0x%08X\r\n", (int)handoff.boot_count, (int)handoff.rcc_rsr);

  logPrintf("\n");

  rtcInit();
  resetInit();
  faultInit();
  threadInit();
  swtimerInit();
  uartInit();
  flashInit();
  qspiInit();
  buttonInit();
  hwInfoInit();

  return true;
}

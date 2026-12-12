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
  uartInit();
  cdcInit();                  // 로그 채널(CDC 1)에 CDC 를 꽂는다. 열기 전에
  logOpen(HW_LOG_CH, 115200); // USB 가 붙기 전 로그는 버퍼에 남았다가 log 스레드가 보낸다

  logPrintf("\n[ Firmware Begin... ]\n");
  logPrintf("Booting..Name \t\t: %s\n", _DEF_BOARD_NAME);
  logPrintf("Booting..Ver  \t\t: %s\n", _DEF_FIRMWATRE_VERSION);
  logPrintf("Booting..Clock\t\t: %d Mhz\n", (int)HAL_RCC_GetSYSCLKFreq() / 1000000);
  logPrintf("Booting..Date \t\t: %s\n", __DATE__);
  logPrintf("Booting..Time \t\t: %s\n", __TIME__);
  logPrintf("Booting..Addr \t\t: 0x%X\n", (unsigned int)&_fw_flash_begin);
  logPrintf("Booting..Handoff\t: boot_count %d, RSR 0x%08X\n", (int)handoff.boot_count, (int)handoff.rcc_rsr);

  logPrintf("\n");

  rtcInit();
  resetInit();
  faultInit();
  assertInit();
  wdgInit();
  threadInit();
  swtimerInit();
  flashInit();
  qspiInit();
  buttonInit();
  i2cInit();
  imuInit();
  heaterInit();
  gpioInit();
  canInit();
  hwInfoInit();

  usbInit();

  return true;
}

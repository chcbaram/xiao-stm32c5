#include "usb.h"


#ifdef _USE_HW_USB
#include "cdc.h"
#include "cli.h"


#if CLI_USE(HW_USB)
static void cliCmd(cli_args_t *args);
#endif
static void usbClockInit(void);

static bool is_init = false;




bool usbInit(void)
{
  usbClockInit();

  tusb_rhport_init_t dev_init =
  {
    .role  = TUSB_ROLE_DEVICE,
    .speed = TUSB_SPEED_AUTO
  };
  bool ret = tusb_init(BOARD_TUD_RHPORT, &dev_init);

  logPrintf("[%s] usbInit()\n", ret ? "OK" : "E_");
  logPrintf("     VID:PID   : %04X:%04X\n", USB_VID, USB_PID);
  logPrintf("     CK48      : %s\n", bspGetClock()->ck48_src == HAL_RCC_CK48_CLK_SRC_HSE ? "HSE" : "HSIDIV3");

#if CLI_USE(HW_USB)
  cliAdd("usb", cliCmd);
#endif
  is_init = ret;
  return ret;
}

bool usbUpdate(void)
{
  tud_task();   // OPT_OS_NONE: 쌓인 이벤트만 처리하고 돌아온다
  return true;
}

bool usbIsConnect(void)
{
  return tud_mounted() && !tud_suspended();
}

void usbDeInit(void)
{
  // 부트로더 → 앱 점프 전 (42). D+ 풀업을 떼고 PC 가 떨어진 것을 볼 시간을 준 뒤 블록을 리셋한다.
  // 앱이 USB 를 처음부터 다시 연다 (앱의 handoff 도 USB 블록을 리셋하지만, 떼는 시간이 없다).
  if (is_init)
  {
    tud_disconnect();
    delay(100);
  }
  HAL_CORTEX_NVIC_DisableIRQ(USB_DRD_FS_IRQn);
  RCC->APB2RSTR |= RCC_APB2RSTR_USBRST;
  RCC->APB2RSTR &= ~RCC_APB2RSTR_USBRST;
  HAL_RCC_USB_DisableClock();
  is_init = false;
}

void USB_DRD_FS_IRQHandler(void)
{
  tud_int_handler(BOARD_TUD_RHPORT);
}

uint32_t usbGetUid(uint32_t *p_uid)
{
  volatile uint32_t *uid = (volatile uint32_t *)UID_BASE;

  p_uid[0] = uid[0];
  p_uid[1] = uid[1];
  p_uid[2] = uid[2];
  return 3;
}

// USB 일련번호 = 칩 UID 96 비트를 16 진수 24 글자로. GUI 가 CDC 두 포트를 이걸로 묶는다 (61 2절)
size_t usbGetSerial(uint16_t desc_str1[], size_t max_chars)
{
  const char hex[] = "0123456789ABCDEF";
  uint32_t uid[3];
  size_t   len = 0;

  usbGetUid(uid);
  for (int w = 2; w >= 0; w--)
  {
    for (int n = 7; n >= 0 && len < max_chars; n--)
    {
      desc_str1[len++] = hex[(uid[w] >> (n * 4)) & 0x0F];
    }
  }
  return len;
}

/*
 * USB 클럭 · 인터럽트
 *   CK48 원천은 bspInit 이 정한다 (21: HSE 48 MHz, 안 뜨면 HSIDIV3)
 *   FreeRTOS API 를 부르는 ISR 이라 우선순위는 syscall 범위(5 이상)로 (NUCLEO 와 같다)
 */
void usbClockInit(void)
{
  HAL_RCC_USB_EnableClock();

  HAL_CORTEX_NVIC_SetPriority(USB_DRD_FS_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_7, HAL_CORTEX_NVIC_SUB_PRIORITY_0);
  HAL_CORTEX_NVIC_EnableIRQ(USB_DRD_FS_IRQn);
}


#if CLI_USE(HW_USB)
void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    uint32_t uid[3];

    usbGetUid(uid);
    cliPrintf("VID:PID     : %04X:%04X\n", USB_VID, USB_PID);
    cliPrintf("Serial(UID) : %08X%08X%08X\n", (int)uid[2], (int)uid[1], (int)uid[0]);
    cliPrintf("CK48        : %s\n", bspGetClock()->ck48_src == HAL_RCC_CK48_CLK_SRC_HSE ? "HSE 48 MHz" : "HSIDIV3");
    cliPrintf("Mounted     : %d\n", tud_mounted());
    cliPrintf("Suspended   : %d\n", tud_suspended());
    for (int ch = 0; ch < CDC_MAX_CH; ch++)
    {
      cliPrintf("CDC %d       : open %d, baud %d, open_cnt %d  (%s)\n",
                ch, cdcIsConnect(ch), (int)cdcGetBaud(ch), (int)cdcGetOpenCount(ch),
                ch == HW_CDC_CH_CLI ? "CLI" : "DATA");
    }
    ret = true;
  }

  // CDC 1 로 연속 증가 패턴을 보내 처리량을 잰다 (PC 에서 받는 쪽은 tools/ 로)
  if (args->argc == 2 && args->isStr(0, "tx") && args->isStr(1, "data"))
  {
    uint8_t  buf[256];
    uint32_t pre_time = millis();
    uint32_t tx_cnt = 0;
    uint8_t  seq = 0;

    while (cliKeepLoop())
    {
      if (millis() - pre_time >= 1000)
      {
        pre_time = millis();
        cliPrintf("tx : %d KB/s\n", (int)(tx_cnt / 1024));
        tx_cnt = 0;
      }
      for (int i = 0; i < (int)sizeof(buf); i++)
        buf[i] = (uint8_t)(seq + i);
      uint32_t n = cdcWrite(HW_CDC_CH_DATA, buf, sizeof(buf));
      seq += (uint8_t)n;
      tx_cnt += n;
      if (n == 0) delay(10);
    }
    ret = true;
  }

  if (ret == false)
  {
    cliPrintf("usb info\n");
    cliPrintf("usb tx data\n");
  }
}
#endif

#endif

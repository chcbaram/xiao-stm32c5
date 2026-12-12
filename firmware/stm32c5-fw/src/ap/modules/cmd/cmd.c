#include "module.h"


#ifdef _USE_HW_CMD
#include "cmd/driver/drv_uart.h"
#include "cmd/process/cmd_boot.h"


/*
 * cmd — CDC 1 으로 온 cmd 패킷을 받아 처리하는 스레드 (앱, 43)
 *
 * CDC 1 은 log 모듈의 LOG 패킷과 같이 쓴다. 받기는 여기서만, 보내기는 uartLock() 으로 나눈다.
 * 명령 처리는 process/cmd_boot.c 가 한다 (cmd → boot 한 방향).
 * usb(cdcInit) · log(logOpen) 뒤에 연다. 63 에서 DEV_INFO 등 장치 공통 명령이 더해진다.
 * 부트로더의 cmd 모듈과 같고, update 대신 스레드로 돈다.
 */


#if CLI_USE(HW_CMD)
static void cliCmd(cli_args_t *args);
#endif
static bool cmdModuleInit(void);
static void cmdThread(void const *arg);

MODULE_DEF(cmd)
{
  .name     = "cmd",
  .priority = MODULE_PRI_LOWEST,
  .init     = cmdModuleInit,
};


// 채널마다 cmd_t 와 cmd_driver_t 를 하나씩 둔다 (FRDM 과 같다). 지금은 CDC 1 하나, 63 에서 UART 가 더해진다
#define CMD_DRIVER_MAX_CH   1

static cmd_t        cmd[CMD_DRIVER_MAX_CH];
static cmd_driver_t cmd_driver[CMD_DRIVER_MAX_CH];

static uint32_t rx_cnt     = 0;     // 받은 패킷
static uint32_t rx_err_cnt = 0;     // 체크섬 · 길이 오류
static uint16_t rx_last    = 0xFFFF;




bool cmdModuleInit(void)
{
  drvUartInit(&cmd_driver[0], HW_CMD_UART_CH, 115200);

  for (uint32_t i = 0; i < CMD_DRIVER_MAX_CH; i++)
  {
    cmdInit(&cmd[i], &cmd_driver[i]);
    cmdOpen(&cmd[i]);
  }

  if (threadCreate("cmd", cmdThread, NULL, _HW_DEF_THREAD_CMD_PRI, _HW_DEF_THREAD_CMD_STACK) != true)
    return false;

#if CLI_USE(HW_CMD)
  cliAdd("cmd", cliCmd);
#endif
  return true;
}

void cmdThread(void const *arg)
{
  (void)arg;

  logPrintf("[OK] Thread Started : CMD\n");

  while (1)
  {
    for (uint32_t i = 0; i < CMD_DRIVER_MAX_CH; i++)
    {
      if (cmdReceivePacket(&cmd[i]) == true)
      {
        rx_cnt++;
        rx_last = cmd[i].packet.cmd;
        if (cmd[i].packet.err_code != OK)
          rx_err_cnt++;

        cmdBootProcess(&cmd[i]);
      }
    }
    delay(1);         // CDC 받기는 폴링 (cmd 응답은 1 ms 늦어도 된다)
  }
}


#if CLI_USE(HW_CMD)
void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    cliPrintf("ch      : uart %d (CDC 1)\n", HW_CMD_UART_CH);
    cliPrintf("max len : %d\n", CMD_MAX_DATA_LENGTH);
    cliPrintf("rx      : %d (err %d)\n", (int)rx_cnt, (int)rx_err_cnt);
    cliPrintf("last    : 0x%04X\n", rx_last);
    ret = true;
  }

  if (ret == false)
  {
    cliPrintf("cmd info\n");
  }
}
#endif

#endif

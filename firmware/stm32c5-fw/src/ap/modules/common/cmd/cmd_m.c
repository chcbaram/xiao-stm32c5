#include "module.h"


#ifdef _USE_HW_CMD
#include "common/cmd/driver/drv_uart.h"
#include "common/cmd/process/cmd_boot.h"
#include "common/cmd/process/cmd_dev.h"


#define CMD_RX_PER_LOOP_MAX 32

/*
 * cmd — CDC 1 으로 온 cmd 패킷을 받아 처리하는 스레드 (앱, 43)
 *
 * CDC 1 은 log 모듈의 LOG 패킷과 같이 쓴다. 받기는 여기서만, 보내기는 uartLock() 으로 나눈다.
 * 명령 처리는 process/ 가 한다: 장치 공통(0x01xx)과 모듈 명령은 cmd_dev (cmd → dev, 63 · 66b), 나머지는 cmd_boot (cmd → boot).
 * 스트림 (64): 매 바퀴 cmdDevUpdate 가 dev 의 찬 묶음을 STREAM 패킷으로 보낸다. 받기 쪽 cmd_t 의 버퍼는
 * 반쯤 받은 패킷을 쥐고 있을 수 있어서, 스트림은 같은 드라이버에 꽂은 보내기 전용 cmd_tx 로 보낸다.
 * CDC 1 이 닫히거나 다시 열리면 모든 스트림을 멈춘다 (61 7절).
 * usb(cdcInit) · log(logOpen) 뒤에 연다.
 * 부트로더의 cmd 모듈과 같고, update 대신 스레드로 돈다.
 */


static bool cmdModuleInit(void);
static void cmdThread(void const *arg);
static void cliCmd(cli_args_t *args);

MODULE_DEF(cmd)
{
  .name     = "cmd",
  .priority = MODULE_PRI_LOWEST,
  .init     = cmdModuleInit,
};


/*
 * cmd 채널 — 채널마다 cmd_t 와 cmd_driver_t 를 하나씩 둔다 (FRDM 과 같다).
 * 더할 때는 여기에 이름을 넣고 cmdModuleInit 에서 드라이버를 꽂는다. 채널마다 드라이버 종류가 다를 수 있다.
 * 드라이버를 꽂지 않은 채널은 열지 않고 [E_] 로 알린다 (폴트 대신).
 */
typedef enum
{
  CMD_CH_CDC = 0,           // CDC 1 (log 의 LOG 패킷과 같이 쓴다)
  CMD_CH_MAX
} cmd_ch_t;

static cmd_t        cmd[CMD_CH_MAX];
static cmd_t        cmd_tx[CMD_CH_MAX];
static cmd_driver_t cmd_driver[CMD_CH_MAX];

static uint32_t rx_cnt     = 0;     // 받은 패킷
static uint32_t rx_err_cnt = 0;     // 체크섬 · 길이 오류
static uint16_t rx_last    = 0xFFFF;




bool cmdModuleInit(void)
{
  drvUartInit(&cmd_driver[CMD_CH_CDC], HW_CMD_UART_CH, 115200);

  for (uint32_t i = 0; i < CMD_CH_MAX; i++)
  {
    if (cmd_driver[i].open == NULL)
    {
      logPrintf("[E_] cmdModuleInit()\n");
      logPrintf("     ch %d no driver\n", (int)i);
      continue;
    }
    cmdInit(&cmd[i], &cmd_driver[i]);
    cmdOpen(&cmd[i]);
    cmdInit(&cmd_tx[i], &cmd_driver[i]);
    cmdOpen(&cmd_tx[i]);
  }
  // 자기 스레드에서 보내는 모듈(CAN)은 CDC 1 드라이버에 자기 cmd_t 를 꽂는다
  cmdDevAttach(&cmd_driver[CMD_CH_CDC]);

  if (threadCreate("cmd", cmdThread, NULL, _HW_DEF_THREAD_CMD_PRI, _HW_DEF_THREAD_CMD_STACK) != true)
    return false;

  cliAdd("cmd", cliCmd);
  return true;
}

void cmdThread(void const *arg)
{
  uint32_t open_cnt = cdcGetOpenCount(HW_CDC_CH_DATA);
  bool     is_connected;

  (void)arg;

  logPrintf("[OK] Thread Started : CMD\n");

  while (1)
  {
    for (uint32_t i = 0; i < CMD_CH_MAX; i++)
    {
      // 쌓인 패킷을 한 바퀴에 처리한다. 상한은 update(주기 송신 · 스트림)가 밀리지 않게
      for (uint32_t n = 0; n < CMD_RX_PER_LOOP_MAX; n++)
      {
        if (cmdReceivePacket(&cmd[i]) != true)
          break;

        rx_cnt++;
        rx_last = cmd[i].packet.cmd;
        if (cmd[i].packet.err_code != OK)
          rx_err_cnt++;

        if (cmdDevProcess(&cmd[i]) != true)
          cmdBootProcess(&cmd[i]);
      }
    }

    is_connected = cdcIsConnect(HW_CDC_CH_DATA) && cdcGetOpenCount(HW_CDC_CH_DATA) == open_cnt;
    open_cnt     = cdcGetOpenCount(HW_CDC_CH_DATA);
    cmdDevUpdate(&cmd_tx[CMD_CH_CDC], is_connected);
    delay(1); // CDC 받기는 폴링 (cmd 응답은 1 ms 늦어도 된다)
  }
}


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

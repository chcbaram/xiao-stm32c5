#include "cmd/driver/drv_uart.h"


/*
 * cmd 전송 계층 — uart 채널 (43)
 *
 * HW_CMD_CH 는 uart 가상 채널로 꽂힌 CDC 1 이다 (cdcInit 이 uartSetDriver 를 부른다).
 * CDC 1 에는 log 드라이버도 LOG 패킷을 쓴다. 패킷이 섞이지 않게 쓰는 동안 logLock() 을 잡는다.
 * FRDM-IMXRT1186 drv_uart.c 를 가져왔다 (보율 바꾸기 · RX 필터는 뺐다).
 */


static bool     drvUartOpen(void *args);
static bool     drvUartClose(void *args);
static uint32_t drvUartAvailable(void *args);
static bool     drvUartFlush(void *args);
static uint8_t  drvUartRead(void *args);
static uint32_t drvUartWrite(void *args, uint8_t *p_data, uint32_t length);




bool drvUartInit(cmd_driver_t *p_driver, uint8_t ch, uint32_t baud)
{
  p_driver->args[0]   = ch;
  p_driver->args[1]   = baud;

  p_driver->open      = drvUartOpen;
  p_driver->close     = drvUartClose;
  p_driver->available = drvUartAvailable;
  p_driver->flush     = drvUartFlush;
  p_driver->read      = drvUartRead;
  p_driver->write     = drvUartWrite;
  return true;
}




static bool drvUartOpen(void *args)
{
  uint32_t *p_args = (uint32_t *)args;

  // log 가 같은 채널을 이미 열었다. 다시 열어도 CDC 채널은 그대로다
  return uartOpen((uint8_t)p_args[0], p_args[1]);
}

static bool drvUartClose(void *args)
{
  (void)args;
  return true;      // log 가 같이 쓰므로 닫지 않는다
}

static uint32_t drvUartAvailable(void *args)
{
  uint32_t *p_args = (uint32_t *)args;

  return uartAvailable((uint8_t)p_args[0]);
}

static bool drvUartFlush(void *args)
{
  uint32_t *p_args = (uint32_t *)args;

  return uartFlush((uint8_t)p_args[0]);
}

static uint8_t drvUartRead(void *args)
{
  uint32_t *p_args = (uint32_t *)args;

  return uartRead((uint8_t)p_args[0]);
}

static uint32_t drvUartWrite(void *args, uint8_t *p_data, uint32_t length)
{
  uint32_t *p_args = (uint32_t *)args;
  uint32_t  ret;

  logLock();
  ret = uartWrite((uint8_t)p_args[0], p_data, length);
  logUnLock();
  return ret;
}

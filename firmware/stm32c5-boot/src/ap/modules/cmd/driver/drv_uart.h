#ifndef DRV_UART_H_
#define DRV_UART_H_


#include "ap_def.h"
#include "cmd.h"


bool drvUartInit(cmd_driver_t *p_driver, uint8_t ch, uint32_t baud);


#endif

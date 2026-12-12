#ifndef HW_DEF_H_
#define HW_DEF_H_



#include "bsp.h"


#define _DEF_FIRMWATRE_VERSION    "V261212R3"
#define _DEF_BOARD_NAME           "XIAO-C5-FW"



//-- RTOS (26)
//
#define _USE_HW_RTOS

#define _USE_HW_THREAD
#define      HW_THREAD_MAX_CNT          16

#define _HW_DEF_THREAD_MAIN_PRI         osPriorityNormal
#define _HW_DEF_THREAD_MAIN_STACK       (2*1024)


#define _USE_HW_LED
#define      HW_LED_MAX_CH          1     // USER_LED (PB12, active-low)



#endif

#include "ap.h"




void apInit(void)
{
  moduleInit();
  threadBegin();

  logBoot(false);
}

void apMain(void)
{
  uint32_t pre_time;


  pre_time = millis();
  while (1)
  {
    if (millis() - pre_time >= 500)
    {
      pre_time = millis();
      ledToggle(_DEF_LED1);
    }
    moduleUpdate();
    delay(2);
  }
}

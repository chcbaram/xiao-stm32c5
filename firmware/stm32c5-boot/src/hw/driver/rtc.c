#include "rtc.h"
#include "cli.h"


#ifdef _USE_HW_RTC
#include "stm32c5xx_ll_tamp.h"


/*
 * rtc — 백업 레지스터 (TAMP BKPxR) 와 달력. NUCLEO-C5A3ZG rtc.c 와 같은 함수 이름.
 *
 * 달력은 HW_RTC_CALENDAR 가 있을 때만 (앱). 부트로더는 백업 레지스터만 쓴다.
 *
 * RTC 클럭 원천은 백업 도메인을 리셋해야만 바꿀 수 있다. NUCLEO 의 HAL_RCC_RTC_SetKernelClkSource() 는
 * 원천이 다르면 리셋해서 리셋 원인 · 부팅 요청이 지워지고, LSE 가 다시 뜰 때까지(1~2 초) 기다린다.
 * 그래서 원천이 비어 있을 때만 LSE 로 고르고(리셋 없이 된다), LSE 가 준비되기 전이면 처음 쓸 때 다시 한다.
 */
#ifdef HW_RTC_CALENDAR
#include "stm32c5xx_ll_rcc.h"
#include "stm32c5xx_ll_rtc.h"
#endif

_Static_assert(RTC_REG_MAX == LL_TAMP_BKP_NUMBER, "RTC_REG_MAX");


#if CLI_USE(HW_RTC)
static void cliCmd(cli_args_t *args);
#endif
#ifdef HW_RTC_CALENDAR
static bool    rtcCalendarBegin(void);
static bool    rtcCalendarInit(void);
static bool    rtcWriteDateTime(const hal_rtc_date_t *p_date, const hal_rtc_time_t *p_time);
static uint8_t rtcCalcWeekday(const rtc_date_t *rtc_date);
#endif

static bool is_init     = false;
#ifdef HW_RTC_CALENDAR
static bool is_calendar = false;
#endif




bool rtcInit(void)
{
  HAL_PWR_DisableRTCDomainWriteProtection();
  HAL_RCC_RTCAPB_EnableClock();

  is_init = true;
  logPrintf("[OK] rtcInit()\n");

#ifdef HW_RTC_CALENDAR
  rtcCalendarBegin();
  logPrintf("     calendar %s\n", is_calendar ? "on" : "off (LSE not ready, start at first use)");
#endif

#if CLI_USE(HW_RTC)
  cliAdd("rtc", cliCmd);
#endif
  return true;
}

bool rtcSetReg(uint32_t index, uint32_t data)
{
  if (index >= RTC_REG_MAX)
    return false;

  LL_TAMP_BKP_SetRegister(index, data);
  return true;
}

bool rtcGetReg(uint32_t index, uint32_t *p_data)
{
  if (index >= RTC_REG_MAX)
    return false;

  *p_data = LL_TAMP_BKP_GetRegister(index);
  return true;
}

#ifdef HW_RTC_CALENDAR
bool rtcGetInfo(rtc_info_t *rtc_info)
{
  if (rtcGetTime(&rtc_info->time) != true)
    return false;
  if (rtcGetDate(&rtc_info->date) != true)
    return false;
  return true;
}

bool rtcGetTime(rtc_time_t *rtc_time)
{
  hal_rtc_time_t time = {0, };

  if (rtcCalendarBegin() != true)
    return false;
  if (HAL_RTC_CALENDAR_GetTime(&time) != HAL_OK)
    return false;

  rtc_time->hours   = time.hour;
  rtc_time->minutes = time.min;
  rtc_time->seconds = time.sec;
  return true;
}

bool rtcGetDate(rtc_date_t *rtc_date)
{
  hal_rtc_date_t date = {0, };

  if (rtcCalendarBegin() != true)
    return false;
  if (HAL_RTC_CALENDAR_GetDate(&date) != HAL_OK)
    return false;

  rtc_date->year  = date.year;
  rtc_date->month = (uint8_t)date.mon;
  rtc_date->day   = date.mday;
  rtc_date->week  = (uint8_t)date.wday;
  return true;
}

bool rtcSetTime(rtc_time_t *rtc_time)
{
  hal_rtc_time_t time = {0, };

  if (rtcCalendarBegin() != true)
    return false;

  time.am_pm = HAL_RTC_TIME_FORMAT_AM_24H;
  time.hour  = rtc_time->hours;
  time.min   = rtc_time->minutes;
  time.sec   = rtc_time->seconds;
  return rtcWriteDateTime(NULL, &time);
}

bool rtcSetDate(rtc_date_t *rtc_date)
{
  hal_rtc_date_t date = {0, };

  if (rtcCalendarBegin() != true)
    return false;

  date.year = rtc_date->year;
  date.mon  = (hal_rtc_month_t)rtc_date->month;
  date.mday = rtc_date->day;
  date.wday = (hal_rtc_weekday_t)rtcCalcWeekday(rtc_date);
  return rtcWriteDateTime(&date, NULL);
}

bool rtcCalendarBegin(void)
{
  if (is_calendar == true)
    return true;
  if (LL_RCC_LSE_IsReady() == 0)
    return false;

  if (LL_RCC_GetRTCClockSource() == LL_RCC_RTC_CLKSOURCE_NONE)
    LL_RCC_SetRTCClockSource(LL_RCC_RTC_CLKSOURCE_LSE);
  if (LL_RCC_GetRTCClockSource() != LL_RCC_RTC_CLKSOURCE_LSE)
    return false;
  if (HAL_RCC_RTC_EnableKernelClock() != HAL_OK)
    return false;

  // 달력이 설정된 적이 없다 (백업 도메인이 새로 켜졌다). 리셋으로는 그대로 남아 계속 간다
  if (LL_RTC_IsActiveFlag_INITS() == 0)
  {
    hal_rtc_date_t date = {0, };
    hal_rtc_time_t time = {0, };

    if (rtcCalendarInit() != true)
      return false;

    date.year  = 26;
    date.mon   = HAL_RTC_MONTH_JANUARY;
    date.mday  = 1;
    date.wday  = HAL_RTC_WEEKDAY_THURSDAY;
    time.am_pm = HAL_RTC_TIME_FORMAT_AM_24H;
    if (rtcWriteDateTime(&date, &time) != true)
      return false;
  }

  is_calendar = true;
  return true;
}

bool rtcCalendarInit(void)
{
  hal_rtc_config_t          config     = {0, };
  hal_rtc_calendar_config_t cal_config = {0, };


  // LSE(32768Hz) / (127+1) / (255+1) = 1Hz
  config.mode          = HAL_RTC_MODE_BCD;
  config.asynch_prediv = 127;
  config.synch_prediv  = 255;

  cal_config.hour_format            = HAL_RTC_CALENDAR_HOUR_FORMAT_24;
  cal_config.bypass_shadow_register = HAL_RTC_CALENDAR_SHADOW_REG_BYPASS;

  HAL_RTC_DisableWriteProtection();
  if (HAL_RTC_EnterInitMode() != HAL_OK)
  {
    HAL_RTC_EnableWriteProtection();
    return false;
  }

  HAL_RTC_SetConfig(&config);
  HAL_RTC_CALENDAR_SetConfig(&cal_config);

  HAL_RTC_ExitInitMode();
  HAL_RTC_EnableWriteProtection();
  return true;
}

bool rtcWriteDateTime(const hal_rtc_date_t *p_date, const hal_rtc_time_t *p_time)
{
  // 달력(TR/DR) 쓰기는 쓰기 보호 해제 + 초기화 모드에서만 된다
  HAL_RTC_DisableWriteProtection();
  if (HAL_RTC_EnterInitMode() != HAL_OK)
  {
    HAL_RTC_EnableWriteProtection();
    return false;
  }

  if (p_time != NULL)
    HAL_RTC_CALENDAR_SetTime(p_time);
  if (p_date != NULL)
    HAL_RTC_CALENDAR_SetDate(p_date);

  HAL_RTC_ExitInitMode();
  HAL_RTC_EnableWriteProtection();
  return true;
}

// Sakamoto. 0(일) ~ 6(토) → HAL 1(월) ~ 7(일)
uint8_t rtcCalcWeekday(const rtc_date_t *rtc_date)
{
  static const uint8_t t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  uint32_t y = 2000 + rtc_date->year;
  uint32_t m = rtc_date->month;
  uint32_t d = rtc_date->day;
  uint32_t w;

  if (m < 1 || m > 12)
    return HAL_RTC_WEEKDAY_MONDAY;
  if (m < 3)
    y -= 1;
  w = (y + y/4 - y/100 + y/400 + t[m - 1] + d) % 7;

  return (w == 0) ? HAL_RTC_WEEKDAY_SUNDAY : (uint8_t)w;
}
#endif


#if CLI_USE(HW_RTC)
void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    uint32_t data;

    cliPrintf("is_init  : %d\n", is_init);
#ifdef HW_RTC_CALENDAR
    cliPrintf("calendar : %d  (LSE ready %d, src %d)\n",
              is_calendar, (int)LL_RCC_LSE_IsReady(), (int)(LL_RCC_GetRTCClockSource() >> RCC_RTCCR_RTCSEL_Pos));
#endif
    cliPrintf("reg      : %d (TAMP BKPxR, not 0 only)\n", RTC_REG_MAX);
    for (uint32_t i = 0; i < RTC_REG_MAX; i++)
    {
      rtcGetReg(i, &data);
      if (data != 0)
        cliPrintf("  %2d : 0x%08X\n", (int)i, (unsigned)data);
    }
    ret = true;
  }

  if (args->argc == 4 && args->isStr(0, "set") && args->isStr(1, "reg"))
  {
    uint32_t index = args->getData(2);
    uint32_t data  = args->getData(3);

    if (rtcSetReg(index, data) == true)
      cliPrintf("%d : 0x%08X\n", (int)index, (unsigned)data);
    else
      cliPrintf("index 0 ~ %d\n", RTC_REG_MAX - 1);
    ret = true;
  }

#ifdef HW_RTC_CALENDAR
  if (args->argc == 2 && args->isStr(0, "get") && args->isStr(1, "info"))
  {
    rtc_info_t rtc_info;

    while (cliKeepLoop())
    {
      if (rtcGetInfo(&rtc_info) == true)
      {
        cliPrintf("Y:%02d M:%02d D:%02d W:%d, H:%02d M:%02d S:%02d\n",
                  rtc_info.date.year, rtc_info.date.month, rtc_info.date.day, rtc_info.date.week,
                  rtc_info.time.hours, rtc_info.time.minutes, rtc_info.time.seconds);
      }
      else
      {
        cliPrintf("calendar off (LSE not ready)\n");
      }
      delay(1000);
    }
    ret = true;
  }

  if (args->argc == 5 && args->isStr(0, "set") && args->isStr(1, "time"))
  {
    rtc_time_t rtc_time;

    rtc_time.hours   = args->getData(2);
    rtc_time.minutes = args->getData(3);
    rtc_time.seconds = args->getData(4);

    if (rtcSetTime(&rtc_time) == true)
      cliPrintf("H:%02d M:%02d S:%02d\n", rtc_time.hours, rtc_time.minutes, rtc_time.seconds);
    else
      cliPrintf("set time failed\n");
    ret = true;
  }

  if (args->argc == 5 && args->isStr(0, "set") && args->isStr(1, "date"))
  {
    rtc_date_t rtc_date;

    rtc_date.year  = args->getData(2);
    rtc_date.month = args->getData(3);
    rtc_date.day   = args->getData(4);

    if (rtcSetDate(&rtc_date) == true)
      cliPrintf("Y:%02d M:%02d D:%02d\n", rtc_date.year, rtc_date.month, rtc_date.day);
    else
      cliPrintf("set date failed\n");
    ret = true;
  }
#endif

  if (ret == false)
  {
    cliPrintf("rtc info\n");
    cliPrintf("rtc set reg [index] [data]\n");
#ifdef HW_RTC_CALENDAR
    cliPrintf("rtc get info\n");
    cliPrintf("rtc set time [h] [m] [s]\n");
    cliPrintf("rtc set date [y] [m] [d]\n");
#endif
  }
}
#endif

#endif

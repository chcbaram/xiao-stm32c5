#include "heater.h"


#ifdef _USE_HW_HEATER
#include "cli.h"


/*
 * IMU 히터 (34 앞당김, 핀만) — PA8 → R22 120 Ω → Q1 게이트, R23 10 kΩ 풀다운 (01-board.md 2절)
 *
 *   VSYS 에서 430 Ω × 10 병렬, 약 0.58 W. 지금은 켜고 끄기만 한다. PWM 은 34 에서.
 *   리셋 뒤 PA8 은 아날로그(떠 있음)지만 R23 이 게이트를 당겨 히터는 꺼져 있다. 그래도 출력 Low 로 잡는다.
 *   CLI heater float 는 리셋 상태(아날로그)로 되돌린다 — 노이즈 비교 시험용 (31 확인 필요).
 */
#define HEATER_PORT HAL_GPIOA
#define HEATER_PIN  HAL_GPIO_PIN_8


#if CLI_USE(HW_HEATER)
static void cliCmd(cli_args_t *args);
#endif
static void heaterSetMode(hal_gpio_mode_t mode);

static bool is_on = false;




bool heaterInit(void)
{
  HAL_RCC_GPIOA_EnableClock();
  heaterSetMode(HAL_GPIO_MODE_OUTPUT);
  heaterOff();

#if CLI_USE(HW_HEATER)
  cliAdd("heater", cliCmd);
#endif
  return true;
}

void heaterOn(void)
{
  HAL_GPIO_WritePin(HEATER_PORT, HEATER_PIN, HAL_GPIO_PIN_SET);
  is_on = true;
}

void heaterOff(void)
{
  HAL_GPIO_WritePin(HEATER_PORT, HEATER_PIN, HAL_GPIO_PIN_RESET);
  is_on = false;
}

bool heaterIsOn(void)
{
  return is_on;
}

void heaterSetMode(hal_gpio_mode_t mode)
{
  hal_gpio_config_t gpio_config;


  gpio_config.mode        = mode;
  gpio_config.speed       = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.pull        = HAL_GPIO_PULL_NO;
  gpio_config.output_type = HAL_GPIO_OUTPUT_PUSHPULL;
  gpio_config.init_state  = HAL_GPIO_PIN_RESET;
  HAL_GPIO_Init(HEATER_PORT, HEATER_PIN, &gpio_config);
}

#if CLI_USE(HW_HEATER)
void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    cliPrintf("heater    : %s (PA8 %d)\n", is_on ? "on" : "off", HAL_GPIO_ReadPin(HEATER_PORT, HEATER_PIN) == HAL_GPIO_PIN_SET);
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "on"))
  {
    heaterSetMode(HAL_GPIO_MODE_OUTPUT);
    heaterOn();
    cliPrintf("heater on\n");
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "off"))
  {
    heaterSetMode(HAL_GPIO_MODE_OUTPUT);
    heaterOff();
    cliPrintf("heater off\n");
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "float"))
  {
    heaterSetMode(HAL_GPIO_MODE_ANALOG);
    is_on = false;
    cliPrintf("heater float (PA8 analog, reset state)\n");
    ret = true;
  }

  if (!ret)
  {
    cliPrintf("heater info\n");
    cliPrintf("heater on|off\n");
    cliPrintf("heater float\n");
  }
}
#endif

#endif

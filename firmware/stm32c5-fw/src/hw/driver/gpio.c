#include "gpio.h"



#ifdef _USE_HW_GPIO
#include "cli.h"


/*
 * 이름 붙은 GPIO (32) — NUCLEO-C5A3ZG 의 gpio.c 를 HAL2 로 옮긴 것. 공용 API · CLI 는 같다.
 *
 *   CAN_STB: TCAN3403 대기 핀 (PB14). on = High = 대기, 기본은 off (Low = 동작).
 */


#define NAME_DEF(x) x, #x

typedef struct
{
  hal_gpio_t           port;
  uint32_t             pin;
  uint8_t              mode;
  hal_gpio_pin_state_t on_state;
  hal_gpio_pin_state_t off_state;
  bool                 init_value;
  GpioPinName_t        pin_name;
  const char          *p_name;
} gpio_tbl_t;


#if CLI_USE(HW_GPIO)
static void cliCmd(cli_args_t *args);
#endif


// clang-format off
static const gpio_tbl_t gpio_tbl[GPIO_MAX_CH] =
{
  {HAL_GPIOB, HAL_GPIO_PIN_14, _DEF_OUTPUT, HAL_GPIO_PIN_SET, HAL_GPIO_PIN_RESET, _DEF_LOW, NAME_DEF(CAN_STB)},
};
// clang-format on




bool gpioInit(void)
{
  bool ret = true;

  HAL_RCC_GPIOB_EnableClock();


  for (int i = 0; i < GPIO_MAX_CH; i++)
  {
    gpioPinWrite(i, gpio_tbl[i].init_value);
    gpioPinMode(i, gpio_tbl[i].mode);
  }

  logPrintf("[OK] gpioInit()\n");

#if CLI_USE(HW_GPIO)
  cliAdd("gpio", cliCmd);
#endif

  return ret;
}

bool gpioPinMode(uint8_t ch, uint8_t mode)
{
  bool              ret = true;
  hal_gpio_config_t gpio_config;


  if (ch >= GPIO_MAX_CH)
  {
    return false;
  }

  gpio_config.mode        = HAL_GPIO_MODE_INPUT;
  gpio_config.pull        = HAL_GPIO_PULL_NO;
  gpio_config.speed       = HAL_GPIO_SPEED_FREQ_LOW;
  gpio_config.output_type = HAL_GPIO_OUTPUT_PUSHPULL;
  gpio_config.alternate   = HAL_GPIO_AF_0;
  // 출력으로 바꾸는 순간 지금 써 둔 값을 그대로 낸다 (HAL2 Init 은 init_state 를 핀에 쓴다)
  gpio_config.init_state = (((GPIO_TypeDef *)gpio_tbl[ch].port)->ODR & gpio_tbl[ch].pin) ? HAL_GPIO_PIN_SET : HAL_GPIO_PIN_RESET;

  switch (mode)
  {
    case _DEF_INPUT:
      gpio_config.mode = HAL_GPIO_MODE_INPUT;
      gpio_config.pull = HAL_GPIO_PULL_NO;
      break;

    case _DEF_INPUT_PULLUP:
      gpio_config.mode = HAL_GPIO_MODE_INPUT;
      gpio_config.pull = HAL_GPIO_PULL_UP;
      break;

    case _DEF_INPUT_PULLDOWN:
      gpio_config.mode = HAL_GPIO_MODE_INPUT;
      gpio_config.pull = HAL_GPIO_PULL_DOWN;
      break;

    case _DEF_OUTPUT:
      gpio_config.mode = HAL_GPIO_MODE_OUTPUT;
      gpio_config.pull = HAL_GPIO_PULL_NO;
      break;

    case _DEF_OUTPUT_PULLUP:
      gpio_config.mode = HAL_GPIO_MODE_OUTPUT;
      gpio_config.pull = HAL_GPIO_PULL_UP;
      break;

    case _DEF_OUTPUT_PULLDOWN:
      gpio_config.mode = HAL_GPIO_MODE_OUTPUT;
      gpio_config.pull = HAL_GPIO_PULL_DOWN;
      break;
  }

  HAL_GPIO_Init(gpio_tbl[ch].port, gpio_tbl[ch].pin, &gpio_config);

  return ret;
}

void gpioPinWrite(uint8_t ch, bool value)
{
  if (ch >= GPIO_MAX_CH)
  {
    return;
  }

  if (value)
  {
    HAL_GPIO_WritePin(gpio_tbl[ch].port, gpio_tbl[ch].pin, gpio_tbl[ch].on_state);
  }
  else
  {
    HAL_GPIO_WritePin(gpio_tbl[ch].port, gpio_tbl[ch].pin, gpio_tbl[ch].off_state);
  }
}

bool gpioPinRead(uint8_t ch)
{
  bool ret = false;

  if (ch >= GPIO_MAX_CH)
  {
    return false;
  }

  if (HAL_GPIO_ReadPin(gpio_tbl[ch].port, gpio_tbl[ch].pin) == gpio_tbl[ch].on_state)
  {
    ret = true;
  }

  return ret;
}

void gpioPinToggle(uint8_t ch)
{
  if (ch >= GPIO_MAX_CH)
  {
    return;
  }

  HAL_GPIO_TogglePin(gpio_tbl[ch].port, gpio_tbl[ch].pin);
}




#if CLI_USE(HW_GPIO)
void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info") == true)
  {
    for (int i = 0; i < GPIO_MAX_CH; i++)
    {
      cliPrintf("%d %-16s - %d\n", i, gpio_tbl[i].p_name, gpioPinRead(i));
    }
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "show") == true)
  {
    while (cliKeepLoop())
    {
      for (int i = 0; i < GPIO_MAX_CH; i++)
      {
        cliPrintf("%02d %-16s - %d\n", i, gpio_tbl[i].p_name, gpioPinRead(i));
      }
      delay(100);
      cliMoveUp(GPIO_MAX_CH);
    }
    cliMoveDown(GPIO_MAX_CH);
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "read") == true)
  {
    uint8_t ch;

    ch = (uint8_t)args->getData(1);

    while (cliKeepLoop())
    {
      cliPrintf("gpio read %d : %d\n", ch, gpioPinRead(ch));
      delay(100);
    }

    ret = true;
  }

  if (args->argc == 3 && args->isStr(0, "write") == true)
  {
    uint8_t ch;
    uint8_t data;

    ch   = (uint8_t)args->getData(1);
    data = (uint8_t)args->getData(2);

    gpioPinWrite(ch, data);

    cliPrintf("gpio write %d : %d\n", ch, data);
    ret = true;
  }

  if (ret != true)
  {
    cliPrintf("gpio info\n");
    cliPrintf("gpio show\n");
    cliPrintf("gpio read ch[0~%d]\n", GPIO_MAX_CH - 1);
    cliPrintf("gpio write ch[0~%d] 0:1\n", GPIO_MAX_CH - 1);
  }
}
#endif

#endif

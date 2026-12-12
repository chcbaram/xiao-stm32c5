#include "assert_def.h"


/*
 * assert — HAL 의 파라미터 · 상태 검사와 펌웨어 assert() 실패를 남긴다 (NUCLEO-C5A3ZG 와 같다)
 *
 *   USE_FULL_ASSERT (CMake) 이면 HAL 이 assert_dbg_param_failed · assert_dbg_state_failed 를 부른다.
 *   멈추지 않는다. 앞의 ASSERT_LOG_MAX 개를 기록하고 로그로 알린다. CLI `assert info` 로 본다.
 *   NUCLEO 는 디버거가 붙어 있으면 __BKPT 로 멈춘다. 이 보드는 디버거가 없어 뺐다.
 */
#ifdef USE_FULL_ASSERT
#include "cli.h"
#include "log.h"


#define ASSERT_LOG_MAX      4
#define ASSERT_LOG_NAME_LEN 64
#define ASSERT_LOG_EXPR_LEN 64

typedef enum
{
  ASSERT_TYPE_STM32,
  ASSERT_TYPE_FW,
  ASSERT_TYPE_MAX
} AssertType_t;

typedef struct
{
  AssertType_t type;
  char         name[ASSERT_LOG_NAME_LEN];
  char         expr[ASSERT_LOG_EXPR_LEN];
  uint32_t     line;
} assert_info_t;


#if CLI_USE(HW_ASSERT)
static void cliCmd(cli_args_t *args);
#endif
static void assertProcessFailed(uint8_t *file, uint32_t line, uint8_t *expr, AssertType_t type);


static assert_info_t fail_log[ASSERT_LOG_MAX];
static const char   *fail_type_str[ASSERT_TYPE_MAX] = {"TYPE_STM32", "TYPE_FW"};
static uint16_t      fail_cnt                       = 0;




bool assertInit(void)
{
#if CLI_USE(HW_ASSERT)
  cliAdd("assert", cliCmd);
#endif
  return true;
}

void assertFailed(uint8_t *file, uint32_t line, uint8_t *expr)
{
  assertProcessFailed(file, line, expr, ASSERT_TYPE_FW);
}

void assert_failed(uint8_t *file, uint32_t line)
{
  assertProcessFailed(file, line, NULL, ASSERT_TYPE_STM32);
}

void assert_dbg_param_failed(uint8_t *file, uint32_t line)
{
  assertProcessFailed(file, line, NULL, ASSERT_TYPE_STM32);
}

void assert_dbg_state_failed(uint8_t *file, uint32_t line)
{
  assertProcessFailed(file, line, NULL, ASSERT_TYPE_STM32);
}

void assertProcessFailed(uint8_t *file, uint32_t line, uint8_t *expr, AssertType_t type)
{
  const char *name = strrchr((char *)file, '/');


  name = (name != NULL) ? name + 1 : (char *)file;

  if (fail_cnt >= ASSERT_LOG_MAX)
    return;

  fail_log[fail_cnt].type = type;
  fail_log[fail_cnt].line = line;
  strncpy(fail_log[fail_cnt].name, name, ASSERT_LOG_NAME_LEN - 1);
  strncpy(fail_log[fail_cnt].expr, expr != NULL ? (char *)expr : "", ASSERT_LOG_EXPR_LEN - 1);

  // logPrintf 는 뮤텍스를 쓴다. 인터럽트 안이면 기록만 남긴다
  if (__get_IPSR() == 0)
    logPrintf("[E_] assert %d : %s %s:%d (%s)\n", fail_cnt, fail_type_str[type], name, (int)line, fail_log[fail_cnt].expr);
  fail_cnt++;
}


#if CLI_USE(HW_ASSERT)
void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    cliPrintf("assert cnt : %d\n", fail_cnt);
    for (int i = 0; i < (int)fail_cnt; i++)
    {
      cliPrintf("  %d %s %s:%d (%s)\n", i, fail_type_str[fail_log[i].type], fail_log[i].name, (int)fail_log[i].line, fail_log[i].expr);
    }
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "clear"))
  {
    fail_cnt = 0;
    ret      = true;
  }

  if (ret == false)
  {
    cliPrintf("assert info\n");
    cliPrintf("assert clear\n");
  }
}
#endif

#else
bool assertInit(void)
{
  return true;
}
#endif

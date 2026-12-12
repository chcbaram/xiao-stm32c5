#ifndef MODULE_H_
#define MODULE_H_


#ifdef __cplusplus
extern "C" {
#endif

#include "ap_def.h"


/*
 * 모듈 — 기능 묶음 하나 (stm32h7-lvgl · NUCLEO-C5A3ZG 와 같은 방식)
 *
 *   ap/modules/<묶음>/<이름>.c 에 MODULE_DEF 로 자기를 등록한다 (.module 섹션).
 *   이름 (내 git 프로젝트들의 다수 규칙, 2026-12-12 정함 — 12-project-skeleton.md 2절):
 *     기본은 폴더 이름 = 파일 이름 (imu/imu.c, test/beat/beat.c, boot/boot.c)
 *     같은 이름의 hw 드라이버를 감싸는 스레드는 _task (common/usb/usb_task.c, cmd/cmd_task.c, can/can_task.c)
 *     CLI 는 common/cli/cli.c (가장 많이 쓴 이름)
 *   init()   : 우선순위 순서로 한 번. 스레드가 필요하면 여기서 threadCreate() 로 등록한다.
 *   update() : 스레드가 따로 필요 없는 가벼운 일. apMain 의 moduleUpdate() 가 계속 부른다.
 *
 *   스레드를 쓰는 묶음은 그 스레드가 하는 일을 한 폴더에 모은다
 *   (예: common/cli = cli 스레드, common/usb = usb 스레드, cmd = cmd 스레드 + process/ · driver/).
 */
typedef enum
{
  MODULE_PRI_HIGH = 1,
  MODULE_PRI_1,
  MODULE_PRI_2,
  MODULE_PRI_3,
  MODULE_PRI_4,
  MODULE_PRI_NORMAL,
  MODULE_PRI_LOWEST,
  MODULE_PRI_MAX,
} ModulePriority_t;


typedef struct module_t_
{
  const char        name[32];
  ModulePriority_t  priority;
  bool            (*init)(void);
  void            (*update)(void const *arg);
  void             *arg;
} module_t;


#define MODULE_DEF(x_name) static __attribute__((section(".module"), used)) volatile module_t module_##x_name =


bool moduleInit(void);
bool moduleUpdate(void);

#ifdef __cplusplus
}
#endif

#endif

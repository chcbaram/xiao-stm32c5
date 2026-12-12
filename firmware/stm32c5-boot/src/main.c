#include "main.h"


/*
 * 부트로더 (41) — RTOS 없이 한 루프로 돈다 (40 1절).
 *   bspInit → hwInit → apInit → apMain
 */
int main(void)
{
  bspInit();

  hwInit();
  apInit();
  apMain();

  return 0;
}

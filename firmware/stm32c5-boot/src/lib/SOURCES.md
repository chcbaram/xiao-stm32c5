# src/lib — 가져온 라이브러리

파일을 그대로 복사했다. 고치지 않는다 ([../../../docs/11-sdk-vendoring.md](../../../docs/11-sdk-vendoring.md)).
원본: 앱 `stm32c5-fw/src/lib/` 의 사본 (2026-12-12, 41). 앱과 독립이다 — 앱 쪽을 바꿔도 따라오지 않는다.

| 디렉터리 | 내용 | 버전 | 가져온 범위 |
|---|---|---|---|
| `ST/stm32c5xx_drivers/` | STM32C5 HAL2 · LL 드라이버 | 릴리스 노트 참고 (`Release_Notes.md`) | `hal/` · `ll/` 전부, `os_port/no_os/`, 라이선스 · README. `doc/` · `CMakeLists.txt` 는 뺐다 |
| `ST/CMSIS/Include/` | CMSIS-Core(M) | 6.x (`cmsis_version.h`) | `cmsis_compiler.h` · `cmsis_gcc.h` · `cmsis_version.h` · `core_cm33.h` · `tz_context.h` · `m-profile/` |
| `ST/CMSIS/Device/ST/STM32C5xx/Include/` | STM32C5 장치 헤더 | 2.0.0 (`STM32C5_CMSIS_VERSION`) | `stm32c5xx.h` · `stm32c5a3xx.h` · `system_stm32c5xx.h` |

| `tinyusb/` | TinyUSB | 0.21.0 (`tusb_option.h`) | `LICENSE`, `src/` 의 `tusb.*` · `tusb_option.h` · `common/` · `device/` · `class/cdc/` · `portable/st/stm32_fsdev/` · `osal/` (`osal.h` · `osal_freertos.h` · `osal_none.h`). 빌드에는 장치 쪽만 넣는다(`cdc_host.c` · `hcd_stm32_fsdev.c` 제외) (22) |

HAL 은 `hal/*.c` 를 모두 컴파일하지만 `bsp/device/stm32c5xx_hal_conf.h` 의 `USE_HAL_*_MODULE` 로 켠 것만 실제 코드가 된다.

TinyUSB 설정(`tusb_config.h`)과 디스크립터는 lib 가 아니라 `hw/driver/usb/tinyusb/` 에 둔다 (CDC 2 채널, EP 버퍼 256).

## bsp/ 로 가져와 고친 장치 파일

| 파일 | 원본 | 고친 것 |
|---|---|---|
| `bsp/startup/startup_stm32c5a3xx.c` | NUCLEO `bsp/startup/` | 그대로. 약한 `Reset_Handler` 는 `bsp/handoff.c` 가 대신한다 |
| `bsp/device/system_stm32c5xx.c` | NUCLEO | 그대로 (VTOR 는 벡터 테이블 심볼로 정해진다) |
| `bsp/device/stm32c5xx_hal_conf.h` | NUCLEO | ETH 끔 |
| `bsp/device/stm32c5xx_it.c` | NUCLEO | `fault.h` 를 `_USE_HW_FAULT` 일 때만 |
| `bsp/device/syscalls.c` | NUCLEO | `uart` 를 `_USE_HW_UART` 일 때만 |
| `bsp/device/stm32_external_env.h` | NUCLEO | 그대로 (`HSE_VALUE` 48 MHz — 이 보드와 같다) |
| `bsp/ldscript/stm32c5-fw.ld` | NUCLEO `STM32C5A3xx_FLASH.ld` | 주소 `0x0800_8000`, 끝 `0x080F_C000` |

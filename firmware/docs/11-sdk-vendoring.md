# 11. 라이브러리 가져오기 — NUCLEO-C5A3ZG 에서

> ST HAL · CMSIS · TinyUSB 를 어디서 가져와 어떻게 고정하는지 정한다. 제조사 도구 없이 빌드하려면 필요한 파일이 저장소 안에 있어야 한다. 20 에서 HAL2 · CMSIS 를 가져왔다 — 목록은 `firmware/stm32c5-fw/src/lib/SOURCES.md`. TinyUSB 는 22, FreeRTOS 는 26 에서 더한다.
> 관련: [10-dev-environment.md](10-dev-environment.md) · [12-project-skeleton.md](12-project-skeleton.md)

---

## 1. 가져올 것

같은 칩(STM32C5A3)으로 이미 돌려 본 NUCLEO-C5A3ZG `firmware/stm32c5-ai/src/lib/` 에서 가져온다. 거기서 클럭 · UART · USB CDC · 플래시 · RTC · ETH 를 실제로 확인했다.

| 라이브러리 | NUCLEO 위치 | 버전 | 이 저장소에서 |
|---|---|---|---|
| STM32C5 HAL2 드라이버 | `src/lib/ST/stm32c5xx_drivers` (`hal/` · `ll/` · `os_port/no_os/`) | v2.0.0 | 쓰는 모듈만 |
| CMSIS (Core + Device) | `src/lib/ST/CMSIS` | NUCLEO 와 같다 | Core 헤더 + STM32C5A3 Device 헤더만 |
| TinyUSB | `src/lib/tinyusb` (`stm32_fsdev` DCD, CDC) | 0.21.0 | device · CDC · `stm32_fsdev` 만 |
| FreeRTOS | `src/lib/FreeRTOS` | NUCLEO 와 같다 | **앱에만 (26).** 부트로더는 RTOS 없이 |

가져오지 않는 것: ST USB Device Library · USBX (NUCLEO 에서 비교용으로 넣었던 USB 스택), lwIP (이 보드에는 ETH 가 없다).

## 2. 고정 방식

- 파일을 그대로 복사한다. 고치지 않는다. 고쳐야 하면 `bsp/` 나 `hw/` 에 덮어쓰는 함수를 둔다.
- `src/lib/SOURCES.md` 에 원본 위치 · 버전 · 가져온 날짜 · 파일 목록을 적는다.
- 크기를 줄인다. NUCLEO 의 `ST/CMSIS` 는 14 MB, `stm32c5xx_drivers` 는 11 MB 다. 다른 칩의 Device 헤더, 문서(`doc/`), 템플릿은 가져오지 않는다.
- 부트로더(`stm32c5-boot`)는 자기 `lib/` 를 갖지 않는다. 앱 쪽 `src/lib/` 를 CMake 경로로 가져온다(FRDM-IMXRT1186 과 같다, [12](12-project-skeleton.md)).

## 3. 장치 파일

NUCLEO `src/bsp/` 에서 가져와 이 보드에 맞게 고친다.

| 파일 | 고칠 것 |
|---|---|
| `startup/startup_stm32c5a3xx.c` | 그대로 |
| `device/system_stm32c5xx.c` | 고치지 않는다 — VTOR 는 벡터 테이블 심볼(`__Vectors`)로 정해진다 (20 에서 확인) |
| `device/stm32_external_env.h` | `HSE_VALUE` 48 MHz (NUCLEO 는 다른 값일 수 있다) |
| `device/stm32c5xx_hal_conf.h` | 쓰는 HAL 모듈만 켠다 |
| `ldscript/stm32c5-fw.ld` (이름 바꿈) | 시작 주소, `NO_INIT` 위치 ([02](02-memory-map.md) 4절) |

## 확인 필요

- [x] `HSE_VALUE` — NUCLEO 도 48 MHz, 그대로 쓴다 (20)
- [ ] NUCLEO 의 HAL2 · CMSIS 원본이 어디서 왔는지 (STM32CubeC5 GitHub 태그인지, CubeMX2 가 만든 것인지) — SOURCES.md 에 적으려면 필요하다. 원본을 찾지 못하면 "NUCLEO-C5A3ZG 커밋 `c3d3f7c` 에서 복사" 로 적는다

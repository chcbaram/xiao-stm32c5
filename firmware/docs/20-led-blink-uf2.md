# 20. LED 점멸 — UF2 로 올린 첫 펌웨어

> `stm32c5-fw` 뼈대를 세우고, `tools/mkuf2.py` 로 UF2 를 만들어 TinyUF2 드라이브에 복사했다. PB12 LED 가 깜박이는 것으로 **TinyUF2 → 우리 코드** 로 넘어오는 길을 확인했다(2026-12-12). 넘겨받을 때의 상태는 기록만 해 두고, 읽는 것은 22(USB CDC)에서 한다.
> 관련: [03-boot-chain.md](03-boot-chain.md) · [11-sdk-vendoring.md](11-sdk-vendoring.md) · [12-project-skeleton.md](12-project-skeleton.md) · [02-memory-map.md](02-memory-map.md)

---

## 1. 결과

| 확인 | 결과 |
|---|---|
| 빌드 | gcc 15.3 + CMake + Ninja, 경고 없음. FLASH 3.6 KB · RAM 1.6 KB · NO_INIT 136 B |
| UF2 복사 | `XIAOC5BOOT` 에 복사하자 드라이브가 내려가고 바로 우리 코드가 돈다 |
| LED | 빠르게 3 번 → 1 초 주기. 사용자가 눈으로 확인 |
| 리셋 한 번 | TinyUF2 를 거쳐 다시 우리 코드 (3 번 → 1 초 주기) |
| 리셋 두 번 | `XIAOC5BOOT` 가 다시 뜬다 — **복구 길이 살아 있다** |
| 복사 뒤 USB | PC 에 USB 장치가 남지 않는다 (넘겨받을 때 USB 를 끊으므로, 2절) |

## 2. 만든 것

| 파일 | 하는 일 |
|---|---|
| `CMakeLists.txt` · `tools/arm-none-eabi-gcc.cmake` | 빌드. 타깃 `uf2` · `flash-uf2` |
| `src/main.c` | `bspInit → hwInit → apInit → apMain` (NUCLEO 와 같다, RTOS 없이) |
| `src/bsp/handoff.c` | **`Reset_Handler` 를 대신한다.** 아래 |
| `src/bsp/bsp.c` | HAL 초기화, HSIS 144 MHz, MPU, ICACHE, `delay` · `millis` · `micros` |
| `src/hw/hw.c` · `hw_def.h` | `firm_ver_t`(`+0x400`), LED 하나 |
| `src/hw/driver/led.c` | PB12, **Low 에서 켜진다** |
| `src/ap/ap.c` | 3 번 빠르게 → 1 초 주기 |
| `src/bsp/ldscript/stm32c5-fw.ld` | `0x0800_8000` 벡터 · `0x0800_8400` 버전 · 끝 `0x080F_C000`, NO_INIT `0x2000_0000` 8 KB |
| `tools/mkuf2.py` (저장소 맨 위) | bin → UF2 (family `0x00C5C5C5`), `--deploy` 로 드라이브에 복사 |

### `handoff.c` — 넘겨받기

우리 코드는 리셋 직후가 아니라 **TinyUF2 가 점프해서** 들어온다. TinyUF2 가 무엇을 켜 두고 오는지 모르므로 시작 코드의 약한 `Reset_Handler` 를 대신해 아래 순서로 한다.

1. `MSPLIM` 을 풀고 MSP 를 우리 스택 꼭대기로 다시 잡는다. 들어올 때의 MSP 는 기록한다.
2. **아무것도 바꾸기 전에** 상태를 `handoff`(NO_INIT)에 적는다: VTOR, CONTROL · PRIMASK · BASEPRI, SysTick, 켜 둔 · 걸려 있던 NVIC 인터럽트, RCC(CR · CFGR · 클럭 켜기 · CCIPR · **RSR 리셋 원인**), FLASH ACR, ICACHE, USB(CNTR · BCDR). `boot_count` 는 magic 이 남아 있으면 1 씩 는다.
3. 정리: 인터럽트 끄기, SysTick 멈춤, NVIC 전부 끄고 걸린 것 지우기, **USB 블록 리셋**(D+ 풀업이 끊겨 PC 에서 TinyUF2 장치가 사라진다), ICACHE 끄기(HAL 이 켜진 채로 Start 하면 거부한다).
4. 원래 시작 코드가 하던 일: PSP · 스택 한계, `SystemInit`(FPU · VTOR), `.data` · `.bss`, `main`.

## 3. TinyUF2 에 대해 알게 된 것

| 항목 | 값 | 어디서 |
|---|---|---|
| `INFO_UF2.TXT` | `TinyUF2 Bootloader nofgit`, Model `Seeed XIAO C5`, Board-ID `STM32C5A3-XIAO-C5`, Date `Sep 20 2026`, Flash Size `0x00100000` | 드라이브 |
| family | `0x00C5C5C5` (블록 플래그 `0x2000`) | `CURRENT.UF2` |
| `CURRENT.UF2` | 2 MB, 블록 4096 개. **TinyUF2 영역은 들어 있지 않다** (비어 있는 블록) | 드라이브 |
| 공장 데모 앱 | `0x0800_8000` ~ `0x0802_2000` (104 KB), SP `0x2000_43F0`, Reset `0x0800_EB31` | `CURRENT.UF2` |
| `0x080F_A000` | 256 B, 헤더 `A5 C5 A5 C5 01 00 00 00` — 공장 앱의 설정으로 보인다 (Seeed DTS 의 저장 영역) | `CURRENT.UF2` |
| 복사 뒤 | 드라이브가 내려가고 바로 앱이 돈다 | 이번 시험 |

- 공장 `CURRENT.UF2` 를 `hardware/ref/factory-CURRENT-2026-12-12.uf2` 에 떠 두었다(git 에 넣지 않는다). 이 파일을 다시 복사하면 공장 데모 앱으로 돌아간다(시험하지는 않았다).
- **TinyUF2 자체 이미지는 UF2 드라이브로 뜰 수 없다.** 3 절의 최후 복구(ROM DFU)를 위해 앱이 플래시를 읽어 보내는 방법(22 이후)이 여전히 필요하다 ([03](03-boot-chain.md)).

## 4. 막혔던 지점

- **시스템 Python 이 3.9 다.** `Path | None` 타입 표기에서 멈췄다. `from __future__ import annotations` 로 고쳤다. `tools/` 는 3.9 에서 돌게 쓴다.
- NUCLEO 의 컴파일 옵션은 `-mfpu=fpv4-sp-d16`, 링크 옵션은 `fpv5-sp-d16` 으로 어긋나 있었다. Cortex-M33 에 맞는 `fpv5-sp-d16` 으로 둘 다 맞췄다.
- 벤더 시작 코드의 `Reset_Handler` 는 MSP 를 다시 잡지 않는다(리셋이면 하드웨어가 벡터에서 읽으니 필요 없다). TinyUF2 가 점프 전에 MSP 를 맞춰 주는지 모르므로 우리가 잡는다.

## 5. 검증 방법

```bash
cd firmware/stm32c5-fw
cmake -S . -B build -G Ninja
cmake --build build                     # 빌드 (경고 0)
# 리셋 버튼 두 번 → XIAOC5BOOT 가 뜬다
cmake --build build --target flash-uf2  # 복사
```

- LED: 빠르게 3 번 → 1 초 주기.
- `python3 tools/mkuf2.py build/stm32c5-fw.bin --addr 0x08007F00` 은 **거부되어야 한다** (TinyUF2 영역).
- `arm-none-eabi-nm build/stm32c5-fw.elf | grep Reset_Handler` 가 `handoff.c` 의 것(벡터 테이블 두 번째 워드와 같은 주소)이어야 한다.

## 확인 필요

- [x] `handoff` 기록 내용 — 22 에서 읽었다: HSIDIV3, SysTick · NVIC 꺼짐, USB 클럭 꺼짐, VTOR · MSP 는 우리 값 ([22](22-usb-cli-log.md) 2절)
- [x] `boot_count` 가 리셋 너머로 느는지 — **늘지 않는다.** TinyUF2 가 `0x2000_0000` ~ `0x2000_2000` 을 덮는다(22 무늬 시험). NO_INIT 을 위로 옮긴다 (24)
- [ ] TinyUF2 가 `0x0800_8000` 보다 뒤(`0x0801_A000` 등)에도 UF2 로 쓰는지 — 42 전에 작은 UF2 로 시험
- [ ] 공장 `CURRENT.UF2` 를 다시 복사하면 데모 앱으로 돌아가는지 — 필요할 때
- [x] 리셋 원인(RSR)을 TinyUF2 가 지우는지 — **지운다** (22 에서 RSR 0). 리셋 원인은 다른 길로 남겨야 한다 (24)

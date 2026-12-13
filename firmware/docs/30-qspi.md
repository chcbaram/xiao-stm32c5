# 30. 외부 QSPI 플래시 (PY25Q128HA 16 MB)

> XSPI1 에 붙은 PY25Q128HA 를 HAL2 XSPI 로 직접 몰았다. 1 선 · 4 선, 36 · 72 MHz 로 지우기 · 쓰기 · 읽기 시간을 쟀다. 칩은 공장에서 **16 MB 전부 비어 있고 QE = 0** 이다. 드라이버는 부팅마다 QE 를 **휘발성으로만** 켜고 72 MHz 4 선으로 쓴다(2026-12-12).
> 관련: [01](01-board.md) 2절 핀 · [02](02-memory-map.md) 5절 · [40](40-boot-architecture.md) 2절 레이아웃

---

## 1. 연결과 설정

| 신호 | 핀 | AF |
|---|---|---|
| NCS1 | PB10 | 9 |
| CLK | PB2 | 9 |
| IO0 | PB1 | 11 |
| IO1 | PA5 | 9 |
| IO2 | PA7 | 11 |
| IO3 | PA6 | 9 |

- AF 번호는 Zephyr 4.4 의 `stm32c5(9-a)3c(e-g)ux-pinctrl.dtsi`(UFQFPN48) 에서 읽고 HAL GPIO 헤더의 `HAL_GPIO_AF9_XSPI1_*` · `HAL_GPIO_AF11_XSPI1_*` 정의와 맞췄다. 칩이 첫 시도에 응답했다.
- 커널 클록 HCLK 144 MHz, `CLK = 144 / (prescaler + 1)`. 기본 prescaler 1 → **72 MHz**. 샘플 반 주기 늦춤(`HAL_XSPI_SAMPLE_SHIFT_HALFCYCLE`), DLYB 우회, CS high 2 클록.
- HAL2 XSPI 는 이 저장소에서 처음 쓴다(다른 프로젝트들은 HAL1 `XSPI_HandleTypeDef`). `hal_conf.h` 의 `USE_HAL_XSPI_MODULE` 을 1 로.

### 칩이 알려 준 것

| 항목 | 값 |
|---|---|
| JEDEC ID | `85 20 18` — Puya, 128 Mbit |
| 상태 레지스터 (공장) | SR1 0x00 · SR2 0x00 (**QE 0**) · SR3 0x00 — 보호 비트 없음 |
| SFDP | rev 1.0, 기본 표 9 dword(QE 요구 방식 필드가 없는 판). 지우기 4 KB `0x20` · 32 KB `0x52` · 64 KB `0xD8`, 1-1-4 읽기 `0x6B` 더미 8 |
| 내용 | **16 MB 전부 0xFF** (`qspi blank 0 0x1000000`) — Seeed 가 넣어 둔 것이 없다 |

### QE — 휘발성으로만

4 선(0x6B · 0x32)은 QE = 1 이어야 한다. QE 는 비휘발성 상태 레지스터라 바꾸면 칩에 남는다. 그래서 **0x50(휘발성 쓰기 허용) → 0x31(SR2 쓰기)** 로 휘발성만 켠다. 전원이 꺼지거나 칩 리셋(0x66 · 0x99)이면 0 으로 돌아가므로, `qspiInit()` 이 리셋 → QE 켜기를 매번 한다. 실패하면 1 선으로 그대로 간다.

## 2. 드라이버

`hw/driver/qspi.c`, `common/hw/include/qspi.h`.

> 2026-12-13 (V261213R40): `qspi.h` 를 예전 프로젝트의 최근 판(nu40dk-kit · NUCLEO-C5 `995641`)으로 되돌렸다 (사용자 요청, [14](14-common-api-review.md)). 칩 크기 · 페이지 · 섹터 · 블록 · 메모리 맵 주소 define 은 `qspi.c` 안으로. 동작은 stm32h563-core 판을 따른다: 메모리 맵 중의 `qspiRead` 는 메모리 맵에서 복사, 쓰기 · 지우기 · 리셋은 잠깐 풀고 되돌린다. 보드에서 `flash-cdc` 두 번(새 앱이 슬롯에 받음) · `qspi bench 0xF00000` 확인. 부트로더(B261213R16)도 같은 파일로 바꿔 UF2 로 썼고, 다른 이미지(V261213R42)를 `flash-cdc` 로 보내 새 부트로더가 slot1 → 내장 플래시로 옮기고 confirmed 까지 가는 것을 확인했다 (같은 이미지는 `bootIsSameImage` 로 건너뛰므로 버전을 올려 시험)

| API | 내용 |
|---|---|
| `qspiInit` | GPIO · XSPI1 · 칩 리셋 · ID · 상태 · QE 휘발성 켜기 |
| `qspiRead` | 간접 읽기 (`0x6B` 4 선 또는 `0x0B` 1 선, 더미 8) |
| `qspiWrite` | 256 B 페이지 경계로 나눠 쓴다 (`0x32` / `0x02`). 지운 곳에만 |
| `qspiErase` | 4 KB 섹터 단위. 64 KB 로 정렬된 부분은 블록 지우기 |
| `qspiEraseBlock` · `qspiEraseSector` · `qspiEraseChip` | 64 KB · 4 KB · 칩 전체 (칩 전체는 CLI 에 두지 않는다) |
| `qspiSetXipMode` · `qspiGetXipMode` · `qspiEnableMemoryMappedMode` | 메모리 맵 켜고 끄기 (`qspiGetAddr()` 에서 읽힌다). 켤 때 · 쓰기 지우기 뒤 ICACHE 무효화 |
| `qspiReset` | 칩 리셋 (0x66 · 0x99) 뒤 4 선이었으면 QE 를 다시 켠다 |
| `qspiGetStatus` | SR1 WIP = 0 이면 true |
| `qspiGetInfo` | 크기 · 섹터 · 페이지 수, `device_id` = JEDEC ID |

- 끝나기 기다리기는 XSPI 자동 폴링(SR1 WIP = 0)으로 한다. 쓰기 허용은 WEL = 1 을 폴링으로 확인.
- 외부 플래시에는 거부 범위가 없다(내장 플래시와 달리 망가져도 부팅에 상관없다). 슬롯 판정(TAG · CRC)은 46 에서 위의 계층(`boot` 모듈)이 맡는다.

CLI: `qspi info` · `init` · `sfdp` · `clk <n>` · `quad on|off` · `read` · `blank` · `erase` · `write` · `bench <64K 블록>`

## 3. 잰 값 (시험 블록 `0xFF_0000`, V261212R14 · R15)

`qspi bench` — 빈 블록 지우기 → 64 KB 쓰기 → 간접 읽기 · 메모리 맵 읽기 + 검증 → 데이터가 든 섹터 · 블록 지우기 → 빈칸 확인. 모든 경우 검증 0 오류.

| 모드 | 64 KB 쓰기 | 간접 읽기 | 메모리 맵 읽기 |
|---|---|---|---|
| 1 선 36 MHz | 97 ms (674 KB/s) | 2.1 MB/s | 4.5 MB/s |
| 1 선 72 MHz | 97 ms | 2.1 MB/s | 8.9 MB/s |
| 4 선 36 MHz | 98 ms | 2.1 MB/s | 17.7 MB/s |
| **4 선 72 MHz** (기본) | **97 ms (677 KB/s, 페이지 377 us)** | **2.1 MB/s** | **35 MB/s** |

| 지우기 | 빈 곳 | 데이터가 든 곳 |
|---|---|---|
| 4 KB 섹터 | 1.2 ms | **48 ~ 52 ms** |
| 64 KB 블록 | 21 ms | **120 ~ 128 ms** |

- **쓰기는 칩의 페이지 프로그램 시간에서 막힌다.** 4 선 · 72 MHz 로 올려도 그대로다(256 B 전송은 4 선 72 MHz 에서 약 7 us).
- **간접 읽기는 CPU 에서 막힌다.** HAL `HAL_XSPI_Receive` 가 1 바이트마다 FIFO 플래그를 기다린다. 모드 · 클록을 바꿔도 2.1 MB/s.
- 메모리 맵은 클록 · 선 수에 비례한다. 다만 **켜고 끄는 데 약 2.6 ms** 가 든다. 4 KB 마다 켜고 끄며 복사했더니 1.5 MB/s 로 간접 읽기보다 느렸다 → `qspiRead` 는 간접 읽기로 두고, 큰 범위는 메모리 맵을 한 번 켜고 읽는다.
- 빈 곳 지우기가 빠른 것은 칩이 이미 지워진 곳을 건너뛰는 것으로 보인다. 계획에는 데이터가 든 경우를 쓴다.

## 4. 뜻하는 것 (46)

- 1 MB 슬롯 비우기: 64 KB × 16 → 약 **1.9 s**. 1 MB 쓰기: 약 **1.5 s**. USB 로 받는 속도(935 KB/s)보다 쓰기(677 KB/s)가 느리므로, 받으며 쓰면 쓰기가 상한이다.
- 부트로더가 슬롯을 검증(CRC) · 옮길 때는 메모리 맵으로 읽는다(35 MB/s → 1 MB 에 30 ms). 옮기는 시간은 내장 플래시 쓰기(25: 8 KB 에 약 15 ms → 1 MB 에 약 1.9 s)가 정한다.
- 4 KB 섹터 하나를 지우는 데 약 50 ms. (처음 설계의 A · B 상태 기록용으로 쟀다. 지금은 슬롯 헤더 지우기에 같은 시간이 든다.)

## 5. 막혔던 지점

- 메모리 맵 복사 `qspiRead` 가 더 느렸다 (3절). 되돌렸다.
- 처음 bench 는 빈 블록만 지워서 지우기가 1.2 ms · 21 ms 로 나왔다. 데이터를 쓴 뒤 지우는 시간을 따로 재도록 고쳤다.

## 6. 검증 방법

1. 부팅 로그 `[OK] qspiInit()` · `id 0x85 0x20 0x18, sr 0x00 0x02 0x00, quad, 72 MHz`.
2. `qspi info` · `qspi sfdp`.
3. `qspi blank <addr> <len>` 으로 빈 곳인지 본 뒤 `qspi bench <64K 블록>`.

## 확인 필요

- [ ] 간접 읽기를 빠르게 — DR 을 32 비트로 읽는 자체 루프나 DMA. 46 에서 필요하면
- [ ] 72 MHz 보다 높은 클록 — HCLK 144 MHz 에서 다음 단계는 144 MHz(칩 한도 넘음). 커널 클록을 PSIK 로 바꾸면 다른 값을 고를 수 있다
- [ ] PY25Q128HA 데이터시트의 페이지 · 섹터 · 블록 시간 최대값 — 시간 초과 값(10 ms · 1 s · 4 s)을 데이터시트로 확인
- [ ] 메모리 맵이 켜진 동안 ICACHE 가 `0x9000_0000` 을 캐싱하는지 — 지금은 켤 때마다 무효화한다
- [ ] 메모리 맵 켜고 끄는 2.6 ms 가 어디서 드는지 (HAL abort 대기로 보임)

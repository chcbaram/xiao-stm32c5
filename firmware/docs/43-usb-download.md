# 43. USB 직접 다운로드 (예비 경로)

> 부트로더가 CDC 1 의 cmd 패킷(`02 FD`)으로 앱을 받아 내장 플래시에 쓰고, TAG 를 맨 마지막에 쓴다. 앱은 `FW_UPDATE` 를 받으면 부팅 요청을 남기고 리셋해 부트로더로 넘어간다. PC 는 `tools/download.py` 하나로 — 앱이 돌고 있든 부트로더에 있든 — 리셋 버튼 없이 **80 KB 를 1.6 초**(부트로더에서 바로면 0.5 초)에 쓴다. 쓰다 끊기면 TAG 가 없어 다음 부팅에 부트로더에 머문다(부트로더 B261212R6 · 앱 V261212R18, 2026-12-12).
> 관련: [40](40-boot-architecture.md) 5절 예비 경로 · [42](42-app-jump.md) TAG · [61](61-device-protocol.md) 패킷 · [13](13-coding-rules.md) 모듈 규칙

---

## 1. 흐름

```
PC (download.py)                      앱 V…R18                    부트로더 B…R6
 INFO ─────────────────────────────▶  mode APP
 FW_UPDATE ────────────────────────▶  응답 → resetToBoot()
                                        └ 리셋 → TinyUF2 → 부트로더: MODE_BIT_BOOT → 머묾, USB 엶
 (포트가 사라졌다 다시 나타남, 약 1 초)
 INFO ──────────────────────────────────────────────────────────▶ mode BOOT
 VERSION ───────────────────────────────────────────────────────▶ 지금 앱 판정 · TAG
 FW_BEGIN [size][target 0] ─────────────────────────────────────▶ TAG 페이지(0x0801_8000)를 먼저 지운다
 FW_ERASE ──────────────────────────────────────────────────────▶ 0x0801_A000 부터 size 만큼(8 KB 페이지)
 FW_WRITE [offset][1008 B] × n ─────────────────────────────────▶ offset 은 16 B 단위
 FW_END ────────────────────────────────────────────────────────▶ CRC-16 → TAG 쓰기 → [size][crc]
 (PC 가 자기 CRC 와 비교)
 FW_VERIFY ─────────────────────────────────────────────────────▶ TAG
 FW_JUMP ───────────────────────────────────────────────────────▶ usbDeInit → 앱으로 점프
```

- 명령 번호 · 응답 구조는 FRDM-IMXRT1186 과 같다(`boot_cmd.h`, 61 3절). `cmdproto.py` 를 거의 그대로 가져왔다.
- **TAG 를 맨 먼저 지우고 맨 마지막에 쓴다.** 끊기면 TAG 가 없다 → 판정 `VER` → 부트로더에 머문다.
- `FW_END` 의 크기는 `firm_ver_t.firm_size`(링커 `_fw_flash_size`) — `mkfwtag.py` 와 같은 규칙이라 UF2 로 쓴 것과 USB 로 쓴 것의 TAG 가 같다.
- 대상은 앱(FW)만. 부트로더(BOOT)는 읽기만(UF2 로만 고친다, 40 1절), DATA 는 없다(46 에서 외부 플래시).
- `BAUD` 는 USB CDC 라 없다(`WRONG_CMD`).

## 2. 코드

| 곳 | 파일 | 하는 일 |
|---|---|---|
| 공통(두 프로젝트에 같은 파일) | `common/hw/include/cmd.h` · `common/hw/src/cmd.c` | 패킷 받기 상태 기계 · 보내기 (FRDM, 보율 함수 뺌) |
| | `common/hw/include/boot_cmd.h` | 명령 번호 · `boot_info_t`(124 B) · `boot_version_t`(76 B) |
| 부트로더 | `ap/modules/common/cmd/cmd_mod.c` | 모듈 `cmd` (PRI_3, update). 패킷 받기 → `cmdBootProcess`. CLI `cmd info` |
| | `ap/modules/common/cmd/process/cmd_boot.c` | 위 흐름. `cmd` → `boot` 한 방향 (`bootVerifyFirm` · `bootGetTag` · `bootJumpFirm`) |
| | `ap/modules/common/cmd/driver/drv_uart.c` | 전송 계층 `cmd_driver_t` — uart 가상 채널 1(= CDC 1) |
| 앱 | 위와 같은 구성, `cmd` 는 스레드 (`cmdThread`, 1 ms 폴링, 스택 1536) | `INFO` · `VERSION` · `FW_UPDATE` · `RESET`. 그 밖은 `ERR_CMD_NO_CMD` (63 · 46 에서 더한다) |
| PC | `tools/cmdproto.py` · `tools/download.py` | 패킷을 하나씩 풀어 LOG 는 건너뛰고(`-v` 면 찍고) RESP 만 기다린다 |
| 빌드 | `cmake --build build --target flash-cdc` · VSCode `down-cdc` | 빌드 → `download.py build/stm32c5-fw.bin` |

### CDC 1 을 로그와 같이 쓴다

- 받기: 22 의 log 드라이버는 CDC 1 로 들어온 바이트를 버렸다(`uartFlush`). 이제 버리지 않고 cmd 모듈만 읽는다.
- 보내기: uart 드라이버의 채널 잠금 `uartLock(ch)` · `uartUnLock(ch)` 를 log 와 cmd 전송 계층이 패킷을 쓰는 동안 잡는다 (처음에는 `logLock()` 이었다. cmd 가 "이 채널을 log 가 쓴다" 를 알아야 해서 uart 로 내렸다, 사용자 2026-12-12). 앱은 log 스레드와 cmd 스레드가 따로 쓰므로 이것이 없으면 패킷 바이트가 섞인다. 부트로더는 한 루프라 빈 잠금이다.
- 최대 데이터 길이: 부트로더 1024 B(`FW_WRITE` 4 + 1008), 앱 264 B(61 1절). PC 는 1008 B 씩 보낸다 — 16 B 배수라 쿼드워드가 겹치지 않는다.

## 3. 잰 것 (80 KB 앱, macOS)

| 항목 | 값 |
|---|---|
| 앱 → 부트로더 (`FW_UPDATE` 응답 ~ 부트로더 `INFO`) | 1.0 ~ 1.2 s (TinyUF2 를 지나 USB 다시 열거) |
| `FW_BEGIN` (TAG 페이지 지우기) | < 10 ms |
| `FW_ERASE` 80 KB (11 페이지, 뱅크 1) | **20 ~ 21 ms** (페이지당 약 1.9 ms) |
| `FW_WRITE` 80 개 | 0.44 s, **180 KB/s**, 조각 하나 최대 6 ms |
| `FW_END` (CRC-16 80 KB + TAG) | 30 ~ 40 ms |
| 합계 | 부트로더에서 0.52 s, 앱에서 1.58 ~ 1.78 s |

- **같은 뱅크 지우기 중 USB** (40 5절 · 25 의 걱정): 부트로더(뱅크 1)가 뱅크 1 의 앱 페이지를 지우는 동안 CPU 가 멈추지만, 지우기 응답이 21 ms 에 왔고 오류 · 재시도가 없었다. USB 는 멈추는 동안 NAK 로 버틴다. 904 KB 꽉 찬 앱이면 113 페이지 · 약 0.22 s 로 본다.
- 쓰기 속도는 명령 하나에 응답 하나(왕복)라서 정해진다. 1008 B / 5.5 ms. 앱 크기가 이 정도면 더 줄일 까닭이 없다.

## 4. 확인 (보드)

| 경우 | 결과 |
|---|---|
| 부트로더 R6 를 UF2 로 → 리셋 | 앱 R16 TAG 맞음 → 점프 (42 그대로) |
| `reset boot` → `download.py --info` | `XIAO-C5-BOOT B261212R6 [BOOT]`, 앱 R16 `[TAG] 78600 B crc 0xCD60`, 주소 표 |
| 부트로더에서 R17 내려받기 | 0.53 s, CRC `0xF541` PC 와 같음 → `TAG` → 점프 → `hwinfo` R17 |
| 앱 R17 이 돌 때 내려받기 | `FW_UPDATE` → 1.0 s 뒤 부트로더 → 내려받기 → 점프, 1.58 s |
| **중간에 끊기** (27 KB 쓰고 `RESET`) | 끊기 전 판정 `VER`. 리셋 뒤 `boot : app VER (no or wrong TAG)` → `stay (no valid app)`. `boot info` 에 ver R17 · tag none. 다시 `download.py` 로 복구 |
| 앱 R18 (LED 시험 코드 뺌) 내려받기 | 1.78 s, CRC `0x5856`, `thread info` 에 cmd 스레드 스택 1536 중 1392 남음. LED 가 처음부터 1 초 주기 (눈으로 확인) |

## 5. 그 밖에 바꾼 것

- **앱 `ap.c` 의 시험 LED 를 뺐다.** 20 · 21 · 26 에서 쓰던 "빠르게 3 번 → 클럭 상태 긴 점멸 N 번 → LSE 3 초 기다림"을 지우고 1 초 주기 토글만 남겼다. 클럭 · LSE 는 CLI `clock` 으로 본다. 치명 오류의 10 Hz 깜박임(`rtosFatalBlink`)은 남겼다.
- `hw_def.h` 를 다른 프로젝트(FRDM · stm32h5)와 같은 배치로: 스레드 우선순위 · 스택 → 한 줄 `_USE_HW_*` → 블록들 → `//-- Flash Layout` → `//-- CLI` → 핀 enum. 앱 · 부트로더의 Flash Layout 블록은 글자까지 같게 둔다.
- `hw_info.c` · `osal/thread.c` 의 CLI 를 `#if CLI_USE(HW_INFO)` (그때는 `HW_HW_INFO`) · `CLI_USE(HW_THREAD)` 로 (다른 드라이버와 같게).

## 남은 것

- 부트로더 자신은 USB 로 받지 않는다. 슬롯이 하나라 쓰다 끊기면 부팅할 것이 없다 — UF2 로만 고친다. 두 번째 부트 슬롯은 만들지 않는다(40 1절).
- `download.py` 는 macOS 에서 "번호가 큰 쪽 = DATA" 로 포트를 고른다(`cdc_log.py` 와 같다). 보드가 둘 붙으면 `--port` 로 준다.
- 앱의 `FW_BEGIN` ~ `FW_END` 는 46 (외부 플래시 슬롯, 주 경로). 장치 공통 명령(`DEV_INFO` 등)은 63.

## 확인 필요

- [x] 같은 뱅크 지우기 중 USB 응답 — 80 KB 21 ms, 오류 없음
- [x] 쓰다 끊겼을 때 부트로더에 머무는지 — 머문다, 다시 받으면 복구
- [ ] 904 KB 꽉 찬 앱 (지우기 약 0.22 s · 쓰기 약 5 s 예상)
- [ ] Windows · Linux 에서 `download.py` (포트 이름으로 DATA 고르기)

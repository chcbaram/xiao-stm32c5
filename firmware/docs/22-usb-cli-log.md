# 22. USB 컴포짓 CDC × 2 · CLI · 로그

> TinyUSB 로 USB 장치 하나에 CDC 두 채널을 열었다. **CDC 0 = CLI 전용, CDC 1 = 로그(LOG 패킷)**. 이제 디버거 대신 CLI 와 로그로 보드를 본다. 20 에서 남긴 `handoff` 기록을 읽고, TinyUF2 가 덮는 RAM 범위를 쟀다(2026-12-12).
> 관련: [61-device-protocol.md](61-device-protocol.md) 1 · 2절 · [12-project-skeleton.md](12-project-skeleton.md) 2절 · [02-memory-map.md](02-memory-map.md) 4절

---

## 1. 구성

| 층 | 파일 | 하는 일 |
|---|---|---|
| lib | `src/lib/tinyusb/` | TinyUSB 0.21.0 — 장치 스택 · CDC · `stm32_fsdev` 포트 · FreeRTOS OSAL 만 (676 KB, 호스트 쪽 파일은 빌드에서 뺐다) |
| hw | `hw/driver/usb/usb.c` · `tinyusb/tusb_config.h` · `tinyusb/usb_descriptors.c` | USB 클럭 · 인터럽트(우선순위 7), `tusb_init`, 디스크립터, CLI `usb` |
| hw | `hw/driver/cdc.c` | 채널 번호를 받는 CDC API (`cdcWrite(ch, …)`), DTR 로 "열렸다" 세기, CDC 두 채널을 uart 가상 채널로 꽂는다 |
| hw | `hw/driver/uart.c` | 가상 채널 표. 지금은 `HW_UART_CH_CLI → CDC 0`, `HW_UART_CH_DATA → CDC 1`. 실제 UART(D6 · D7)는 필요할 때 더한다 |
| hw | `hw/driver/log.c` | 로그 버퍼 세 개(boot · list · 보낼 것), LOG 패킷, CLI `log` |
| hw | `hw/driver/hw_info.c` | 확인용 CLI — `hwinfo` · `handoff` · `clock` · `ram` (2026-12-12 에 `hwinfo handoff` 처럼 `hwinfo` 의 하위 명령으로 묶었다. 아래 기록은 그때의 명령 이름이다) |
| common | `common/hw/src/cli.c` · `cli_gui.c`, `common/core/qbuffer.c` · `util_core.c` | NUCLEO 에서 그대로 |
| ap | `ap/modules/common/usb/usb_mod.c` | `tud_task()` 스레드 (AboveNormal, 2 KB) |
| ap | `ap/modules/common/log/log_mod.c` | 쌓인 로그를 CDC 1 로 보내는 스레드 (BelowNormal, 1.5 KB) |
| ap | `ap/modules/common/cli/cli_mod.c` | CLI 스레드 (Normal, 4 KB). CDC 0 이 새로 열리면 프롬프트를 다시 찍는다 |
| ap | `ap/modules/module.c/h` | **최신판으로 바꿨다** (FRDM-IMXRT1186 · STM32H563 · N657 와 같은 파일). 모듈 표가 `const` 라 `.module` 을 RAM(`.data`)에서 FLASH 로 옮겼다. CLI `module info` |
| tools | `tools/cdc_log.py` | CDC 1 의 LOG 패킷을 글자로 풀어 찍는다 (pyserial) |

- `ap/modules/test/beat` (26 의 임시 시험)는 지웠다. LED 1 초 주기는 main 스레드 루프가 낸다.
- 확인용 명령은 처음에 `system` 모듈로 만들었다가, 최근 프로젝트(NUCLEO · FRDM)처럼 hw 드라이버 `hw_info.c` 로 옮겼다(사용자 지적). `reset` 명령은 24 의 `reset.c` 에서.
- 이름 규칙을 바꿨다: 스레드는 `_task` 가 아니라 **`_thread`** ([12](12-project-skeleton.md) 2절, 사용자 결정). 41 에서 다시 바꿨다 — 파일 이름에는 도는 방식을 넣지 않는다(`usb_thread.c` → `usb.c`, `log_thread.c` → `log.c`).

### USB 장치

| 항목 | 값 |
|---|---|
| VID:PID | `CAFE:40C5` — TinyUSB 시험용 VID. **개발용**이다. 공개 배포 전에 정한다 ([40](40-boot-architecture.md)) |
| 제조사 · 제품 | `BARAM` · `XIAO-C5-FW` |
| 일련번호 | 칩 UID 96 비트를 16 진수 24 글자로 (예 `3838333031365105003E0070`) |
| 인터페이스 | itf 0 · 1 `XIAO-C5 CLI` (EP 0x81 · 0x02 · 0x82), itf 2 · 3 `XIAO-C5 DATA` (EP 0x83 · 0x04 · 0x84) |
| macOS 포트 | `/dev/cu.usbmodem<위치>1` = CLI, `…3` = DATA. macOS 는 pyserial 에 인터페이스 이름을 주지 않으므로 `cdc_log.py` 는 같은 VID:PID 중 번호가 큰 쪽을 DATA 로 고른다 |

### 로그의 길

```text
logPrintf() ─┬─ boot 버퍼 2 KB   (CLI `log boot`)
             ├─ list 링 4 KB     (CLI `log list`)
             └─ 보낼 버퍼 4 KB ── 로그 스레드를 깨운다 ── CDC 1 이 열려 있으면 LOG 패킷(02 FD, TYPE 0x03)
```

- `logPrintf` 는 버퍼에 넣고 깨우기만 한다. 부르는 쪽은 USB 를 기다리지 않는다.
- CDC 1 이 닫혀 있으면 보낼 버퍼에 남는다. 열리면 부팅 로그부터 나간다. 넘치면 오래된 것을 버리고 `pend.drop` 에 센다.
- 로그 스레드는 100 ms 마다 한 번 스스로 깬다(포트가 나중에 열린 경우).
- CDC 0(CLI)에는 로그를 내보내지 않는다.

## 2. 확인한 것 (2026-12-12, V261212R6)

| 항목 | 결과 |
|---|---|
| 열거 | CDC 두 포트(`/dev/cu.usbmodem1412301` · `…1412303`), 같은 일련번호 |
| **HSE 48 MHz** | CK48 = HSE 로 USB 가 붙었다 → 21 의 "HSE 가 정말 48 MHz 인지" 확인 |
| CLI | baram-term 과 pyserial 로 `help` · `hwinfo` · `clock` · `usb info` · `module info` · `thread info` · `log info` · `handoff` · `md` · `ram` 응답 |
| 로그 | `cdc_log.py` 로 부팅 로그 전체가 나왔다 (포트를 연 것은 부팅 몇 초 뒤). `pend.drop 0` |
| 스레드 스택 남은 양 | log 1408 / 1536, usb 1576 / 2048, cli 3296 / 4096 B |
| 힙 | 54992 / 65536 B 남음 |
| CDC 1 처리량 | `usb tx data`: 보드 기준 **935 KB/s**, PC 수신 873 KB/s, 순서 틀린 바이트 0 |
| 크기 | FLASH 54 KB · RAM 87 KB (힙 64 KB 포함) |

### TinyUF2 가 넘겨줄 때의 상태 (`handoff`)

| 항목 | 값 | 뜻 |
|---|---|---|
| VTOR · MSP | `0x0800_8000` · `0x2004_0000` | 우리 벡터 표의 첫 값 그대로 |
| SYSCLK | HSIDIV3 (CFGR1 0) | TinyUF2 는 클럭을 리셋 기본값으로 되돌려 놓고 넘긴다 |
| RCC CR1 | `0x22` — HSIDIV3 만, HSE 꺼짐 | HSE · LSE 는 우리가 켠다 |
| SysTick · NVIC | 모두 꺼짐 · 걸린 것 없음 | 정리하고 넘긴다 |
| USB 클럭 (APB2ENR) | 꺼짐 | USB 레지스터는 클럭이 꺼진 채 읽어 `0xFFFFFFFF` 로 나왔다(의미 없음) |
| **RSR** | **0** | TinyUF2 가 리셋 원인 플래그를 지우고 넘긴다 → 앱은 리셋 원인을 RSR 로 알 수 없다 (24) |
| ICACHE CR | `0x4` | 꺼진 상태 |

### TinyUF2 가 덮는 RAM

`ram fill` → 리셋 한 번 → `ram check`:

| 범위 | 결과 |
|---|---|
| `0x2000_009C` ~ `0x2000_2000` (NO_INIT) | **8036 B 전부 바뀌었다.** 그 자리에 TinyUF2 의 글자열(`INDEX.HTM`, `INFO_UF2.TXT`, `CURRENT.UF2`, `TinyUF2 Boot…`)이 있다 — TinyUF2 의 `.data` · `.bss` |
| `0x2001_7E00` ~ `0x2003_FC00` (159 KB) | **바뀐 것 없음** |

- 그래서 지금 NO_INIT(`0x2000_0000`)은 리셋을 넘지 못한다. `boot_count` 가 늘지 않는 것도 이 때문이다. `handoff` 는 TinyUF2 가 넘겨준 **뒤에** 쓰므로 그 부팅 안에서는 맞다.
- **NO_INIT 을 RAM 위쪽(예: `0x2003_C000` 근처)으로 옮긴다 — 24 에서** ([02](02-memory-map.md) 4절). 맨 위 1 KB(`0x2003_FC00` ~)는 MSP 자리라 재지 못했다.
- `0x2000_2000` ~ `0x2001_7E00` 은 우리 `.data` · `.bss` 라 이 시험으로는 알 수 없다. TinyUF2 의 RAM 이 그 안까지 이어지는지는 모른다(옮길 자리를 위쪽으로 잡으면 상관없다).

## 3. 막혔던 지점

- **log 모듈 init 이 Fail, 로그가 안 나왔다.** log 와 usb 가 같은 우선순위(HIGH)여서 log 가 먼저 돌았고, `logOpen → uartOpen` 때 아직 `cdcInit` 이 uart 채널에 CDC 를 꽂기 전이었다. log 를 `MODULE_PRI_1` 로 내렸다. 그 사이 로그는 버퍼에 남아 잃지 않는다.
- **`ram check` 가 기록을 잃었다.** 시험 범위를 NO_INIT 에 적어 두었는데 TinyUF2 가 그 자리를 덮었다(그것이 바로 잴 대상이었다). 범위를 링커 기호로 다시 구하도록 바꿨다.
- 로그 내보내기를 처음에 main 루프의 `update()` 에 두었다. main 이 `delay` 중이면 로그가 멈추고, CDC 1 이 막히면 main 이 붙잡힌다. 스레드로 바꿨다(사용자 지적).

## 4. 검증 방법

1. 리셋 두 번 → VSCode `down-uf2`.
2. `python3 tools/cdc_log.py --list` 로 `CAFE:40C5` 포트 두 개를 본다.
3. CLI 포트(…1)를 baram-term 으로 열고 `hwinfo` · `usb info` · `thread info` · `module info`.
4. `python3 tools/cdc_log.py` — 부팅 로그가 나오는지.
5. RAM: `ram fill` → 리셋 한 번 → `ram check`.
6. 처리량: `cdc_log.py` 는 끄고, DATA 포트를 읽으면서 CLI 에서 `usb tx data` (아무 키로 멈춘다).

## 확인 필요

- [ ] TinyUF2 RAM 의 끝 — `0x2000_2000` 보다 위로 이어지는지 (NO_INIT 을 위로 옮기면 필요 없다)
- [x] 맨 위 1 KB — TinyUF2 는 맨 끝 4 B(`0x2003_FFFC`)만 쓴다 (24)
- [x] LSE 가 처음 뜨는 시간 — 602 ms (24)
- [ ] 1200 bps 터치로 TinyUF2 진입 — 44
- [ ] 호스트가 USB 를 suspend/resume 할 때 (PC 잠자기) 다시 붙는지
- [ ] CDC 0 · 1 을 동시에 크게 쓸 때 서로 막지 않는지 — 63 에서 패킷과 같이
- [ ] VID:PID 를 무엇으로 할지 — 공개 배포 전

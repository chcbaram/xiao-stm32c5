# 22. USB 컴포짓 CDC × 2 · CLI · 로그

> TinyUSB 로 USB 장치 하나에 CDC 두 채널을 열었다. **CDC 0 = CLI 전용, CDC 1 = 로그(LOG 패킷)**. 이제 디버거 대신 CLI 와 로그로 보드를 본다. 20 에서 남긴 `handoff` 기록을 읽고, TinyUF2 가 덮는 RAM 범위를 쟀다(2026-12-12).
> 관련: [61-device-protocol.md](61-device-protocol.md) 1 · 2절 · [12-project-skeleton.md](12-project-skeleton.md) 2절 · [02-memory-map.md](02-memory-map.md) 4절

![USB 컴포짓 CDC × 2 — CLI 와 로그 · 데이터를 다른 길로](images/usb-cdc.svg)

지금(2026-12-13) 모습이다. 22 를 만들 때 CDC 1 에는 LOG 만 다녔다. 그 뒤 cmd(43 · 46 다운로드, 63 장치 명령, 64 스트림)와 can(66b)이 같은 채널에 패킷을 더했다. CDC 1 의 받기는 cmd 스레드 하나만 하고, 보내기는 log · cmd · can 이 `uartLock` 으로 패킷 단위로 나눠 쓴다.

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
| ap | `ap/modules/common/usb/usb_m.c` | `tud_task()` 스레드 (AboveNormal, 2 KB) |
| ap | `ap/modules/common/log/log_m.c` | 쌓인 로그를 CDC 1 로 보내는 스레드 (BelowNormal, 1.5 KB) |
| ap | `ap/modules/common/cli/cli_m.c` | CLI 스레드 (Normal, 4 KB). CDC 0 이 새로 열리면 프롬프트를 다시 찍는다 |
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

### 로그의 길 — 내부 구조

![로그의 내부 구조 — logPrintf 는 버퍼에 넣기만 하고, 보내기는 log 스레드가 한다](images/log-path.svg)

**예전 프로젝트와 달라진 점.** NUCLEO-C5A3ZG 의 `logPrintf` 는 그 자리에서 `uartWrite` 로 바로 보낸다. 실제 UART 라면 괜찮지만 USB CDC 에서는 PC 가 포트를 열지 않았거나 늦게 읽으면, 로그를 찍은 스레드가 USB 를 기다리거나 로그가 버려진다. 그래서 **넣기와 보내기를 나눴다**: `logPrintf` 는 버퍼에 넣고 log 스레드를 깨우기만 하고, 보내기는 log 스레드가 CDC 1 이 열려 있을 때만 한다. 로그는 CLI 포트(CDC 0)가 아니라 CDC 1 로 LOG 패킷에 담아 보낸다. 그래서 baram-term 에는 명령과 응답만 보인다.

#### 버퍼 셋

같은 글자가 세 버퍼에 들어간다. 쓰임이 다르다.

| 버퍼 | 크기 (`hw_def.h`) | 무엇을 | 언제까지 넣나 | 차면 | 보는 법 |
|---|---|---|---|---|---|
| boot | 2 KB `HW_LOG_BOOT_BUF_MAX` | 줄 번호(`%04X` + 탭)를 붙인 글자 | `apInit` 끝의 `logBoot(false)` 까지 — 부팅 로그 | 맨 앞부터 다시 쓴다 | CDC 0 `log boot` |
| list | 4 KB `HW_LOG_LIST_BUF_MAX` | 줄 번호를 붙인 글자 | 계속 — 최근 로그 | 맨 앞부터 다시 쓴다 | CDC 0 `log list` |
| pend | 4 KB `HW_LOG_PEND_BUF_MAX` (qbuffer) | 찍은 글자 그대로 | 계속 (`logDisable()` 이면 멈춘다) | **오래된 바이트부터 버리고** `pend.drop` 에 센다. 줄 중간에서 잘릴 수 있다 | CDC 1 LOG 패킷 → GUI · `cdc_log.py` |

boot · list 는 CDC 1 이 열렸는지와 상관없이 늘 쓴다. 그래서 GUI 없이 baram-term 하나로도 부팅 로그를 볼 수 있다.

#### `logPrintf()` 가 하는 일 (부르는 스레드에서)

1. 뮤텍스를 잡는다 (여러 스레드가 동시에 찍어도 줄이 섞이지 않게).
2. `vsnprintf` 로 256 B 버퍼에 글자를 만든다. 255 자를 넘으면 자른다.
3. boot(부팅 중일 때만) → list → pend 순으로 넣는다.
4. 뮤텍스를 놓고, 세마포어로 log 스레드를 깨운다.

USB 를 건드리지 않으므로 빨리 끝나고, 부르는 쪽은 막히지 않는다. 뮤텍스를 쓰므로 인터럽트 안에서는 부르지 않는다.

#### log 스레드가 하는 일 (`log_m.c` → `logUpdate()`)

1. `logWait(100)` — 깨우는 신호를 기다린다. 신호가 없어도 100 ms 마다 깬다. 로그가 없던 사이에 포트가 열린 경우를 위해서다.
2. CDC 1 이 열려 있는지 본다 (DTR, `cdcIsConnect`). 닫혀 있으면 아무것도 꺼내지 않는다. pend 에 그대로 남는다.
3. 뮤텍스를 잡고 pend 에서 **최대 256 B** 를 꺼낸 뒤 바로 놓는다. USB 로 쓰는 동안에는 잡지 않으므로, 그동안에도 다른 스레드가 `logPrintf` 를 할 수 있다.
4. LOG 패킷(`02 FD | 03 | CMD 0 | ERR 0 | LEN | 글자 | 체크섬`, [61](61-device-protocol.md))을 만든다. `uartLock` 을 잡고 CDC 1 에 쓴다. 같은 채널에 cmd 응답 · STREAM · CAN 패킷도 나가므로 패킷 단위로 잡는다.
5. pend 가 빌 때까지 3 · 4 를 되풀이한다.

스레드 우선순위는 BelowNormal(스택 1.5 KB)이다. 로그를 보내는 일이 cli · cmd 보다 앞서지 않는다.

#### PC 쪽

- 256 B 씩 자르므로 한 줄이 두 패킷에 걸칠 수 있다. GUI 는 받은 글자를 모아 두었다가 `\n` 에서 한 줄로 만든다. 줄 앞의 `[OK]` · `[E_]` · `[W_]` 로 색을 정한다 (`core/src/log.rs`). 그래서 펌웨어 로그는 이 꼬리표로 시작한다.
- GUI 없이 볼 때: `python3 tools/cdc_log.py` — LOG 패킷만 풀어 글자로 찍는다.

### 부팅 로그가 PC 에 닿기까지

![부팅 로그가 PC 에 닿기까지 — USB 가 열리기 전의 로그는 pend 에 쌓아 둔다](images/log-timeline.svg)

`hwInit` 첫머리에서 `logInit` · `cdcInit` · `logOpen` 을 부른다. 이 순서라서 USB 가 붙기 전에 찍은 배너와 init 로그도 잃지 않는다. 다만 pend 는 4 KB 라서, 포트를 오래 열지 않은 채 로그가 많이 나오면 앞쪽이 잘린다. 그때는 CDC 0 에서 `log boot` 로 부팅 로그를 본다.

### 부트로더와 다른 점

| | 앱 | 부트로더 (41) |
|---|---|---|
| 도는 곳 | log 스레드 (`logWait` → `logUpdate`) | log 모듈의 `update` (RTOS 없음, 한 루프) |
| 잠금 · 깨우기 | 뮤텍스 · 세마포어 | 없음 (`_USE_HW_RTOS` 가 없으면 매크로가 비어 있다) |
| `logOpen` | `hwInit` 에서 | log 모듈 init 에서 (usb 모듈 뒤, 42) |
| 포트가 열린 직후 | 바로 보낸다 | **50 ms 기다린 뒤** 보낸다. pyserial 은 열면서 DTR 을 올린 뒤 받기 버퍼를 비운다. 바로 보내면 쌓인 부팅 로그가 PC 에서 버려졌다 (41 에서 잼) |

### 확인용 명령 (CDC 0)

| 명령 | 보이는 것 |
|---|---|
| `log info` | boot · list 의 줄 수와 길이, `pend.available` (지금 쌓인 양 / 4096), `pend.drop` (버린 바이트), `pkt.sent` (보낸 LOG 패킷 수) |
| `log boot` | 부팅 로그 (줄 번호 붙음) |
| `log list` | 최근 로그 (줄 번호 붙음) |

GUI 를 열기 전에 `log info` 를 보면, pend 에 쌓인 양과 보낸 패킷 수가 0 인 것으로 "아직 보내지 않았다" 를 확인할 수 있다.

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
- [ ] 앱의 log 스레드는 CDC 1 이 열리자마자 보낸다. 부트로더처럼 50 ms 를 기다리지 않는다. pyserial 로 열 때 앞쪽 부팅 로그가 PC 에서 버려지는지 확인하지 못했다 (2026-12-13, 코드를 읽다 발견). GUI 의 로그 창에서 배너가 빠지는지 보면 된다

# 44. 진입 경로 정리

> 보드가 살아 있으면 리셋 버튼을 누르지 않는다. 앱 · 부트로더 어디서든 **`reset uf2`** 나 **CDC 1200 bps 터치**로 TinyUF2 드라이브(XIAOC5BOOT)에 들어간다 — RAM 맨 끝 `0x2003_FFFC` 에 TinyUF2 의 더블탭 표시 `0xF01669EF` 를 쓰고 리셋한다. `mkuf2.py --deploy` 가 드라이브가 없으면 스스로 터치해서 `flash-uf2` 가 **3 초**에 끝난다. 부트로더에서 점프해 온 앱은 리셋 원인을 `RESET_BIT_JUMP` 로 본다(부트로더 B261212R7 · 앱 V261212R19, 2026-12-12).
> 관련: [24](24-reset-fault.md) 3절 TinyUF2 가 쓰는 RAM · [40](40-boot-architecture.md) 6절 · [42](42-app-jump.md) 6절 · [43](43-usb-download.md)

---

## 1. 들어가는 길

| 가고 싶은 곳 | 방법 | 남기는 것 | 누가 읽나 |
|---|---|---|---|
| **TinyUF2 드라이브** (UF2 로 부트로더 · 앱 쓰기) | 앱 · 부트로더 CLI `reset uf2` | RAM `0x2003_FFFC` = `0xF01669EF` | TinyUF2 |
| | CDC(어느 채널이든) 1200 bps 로 열었다 닫기 | 같다 | TinyUF2 |
| | `flash-uf2` (`mkuf2.py --deploy`) | 드라이브가 없으면 CDC 1 에 1200 bps 터치 | — |
| | 리셋 버튼 빠르게 두 번 | TinyUF2 자신 | TinyUF2 (보드가 응답하지 않을 때) |
| **우리 부트로더에 머물기** (USB 다운로드) | 앱 CLI `reset boot` | TAMP `HW_RTC_BOOT_MODE` `MODE_BIT_BOOT` | 부트로더 (42) |
| | cmd `FW_UPDATE` (`download.py` 가 보낸다) | 같다 | 부트로더 (43) |
| | 앱이 없거나 TAG 가 틀림 | — | 부트로더 |
| **앱으로** | 그냥 리셋 · 전원 | — | 부트로더가 판정해 점프 |
| | 부트로더 CLI `boot jump` · cmd `FW_JUMP` | TAMP `HW_RTC_RESET_BITS` 원인 `RESET_BIT_JUMP` | 앱 `resetInit()` |
| **ROM DFU** | BOOT 버튼 누른 채 리셋 | — | ROM (45 에서) |

- BOOT 버튼은 리셋 때 누르면 ROM 으로 가므로(03 2절) 우리 부트로더 진입에 쓰지 않는다.
- 1200 bps 터치는 Arduino 에서 쓰는 약속과 같다. 그래서 TinyUF2(UF2 드라이브)로 보낸다. 우리 부트로더로 보내는 길은 cmd `FW_UPDATE` 가 이미 있다.

## 2. TinyUF2 더블탭 표시

24 3절에서 TinyUF2 가 RAM 중 **맨 끝 4 B(`0x2003_FFFC`)만** 쓰고 앱으로 넘길 때 0 으로 지우는 것을 봤다. tinyuf2 `src/main.c` 의 약속:

| 값 | 이름 | TinyUF2 가 하는 일 |
|---|---|---|
| `0xF01669EF` | `DBL_TAP_MAGIC` | UF2 드라이브로 머문다 |
| `0xF02669EF` | `DBL_TAP_MAGIC_QUICK_BOOT` | 더블탭 기다림 없이 바로 앱 (쓰지 않는다) |

```c
void resetToUf2(void)                      // reset.c (앱 · 부트로더)
{
  *(volatile uint32_t *)0x2003FFFC = 0xF01669EF;
  __DSB();
  resetToReset();                          // 원인 SOFT 를 남기고 NVIC 리셋
}
```

- 이 자리는 우리 링커에서 비운 1 KB(`0x2003_FC00` ~) 안이라 앱 · 부트로더가 덮지 않는다 (02 4절).
- **보드에서 확인**: 앱 R19 에서 `reset uf2` → XIAOC5BOOT 가 떴다(`INFO_UF2.TXT`: `TinyUF2 Bootloader nofgit`, `Board-ID: STM32C5A3-XIAO-C5`). 거기에 부트로더 R7 UF2 를 복사했다 — 리셋 버튼 없이 부트로더를 고쳤다.

### 1200 bps 터치 (`cdc.c`)

```c
void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts)
{
  if (dtr)                      cdc_open_cnt[itf]++;
  else if (cdc_baud[itf] == 1200)  { delay(20); resetToUf2(); }   // DTR 내림 + 1200 bps
}
```

- `delay(20)` 은 `SET_CONTROL_LINE_STATE` 의 응답이 PC 로 나갈 시간이다.
- `mkuf2.py` 는 보드 포트(`CAFE:40C5`) 중 번호가 큰 쪽(CDC 1)을 `serial.Serial(port, 1200).close()` 한다. CDC 0 은 baram-term 이 쥐고 있어 건드리지 않는다.

## 3. `RESET_BIT_JUMP` (42 6절에서 남긴 것)

42 에서는 부트로더에 머물다 `boot jump` 로 넘어간 앱이 원인을 `PIN` 으로 봤다 — 리셋이 아니라 남은 원인이 없었다. 그리고 부트로더가 머물 때 횟수를 세고, 앱이 또 셌다.

- 부트로더 `boot.c`: 판정에서 머물렀으면(`resetIsCommit()`, 13 7절에서 `is_stay` 를 옮김) `bootJumpFirm()` 이 점프 전에 `resetMarkReason(RESET_BIT_JUMP)`.
- 앱 `reset.c`: 원인에 `JUMP` 가 있으면 횟수를 더하지 않는다(부트로더가 이미 셌다).
- 부트로더가 판정 뒤 **바로** 점프할 때는 아무것도 쓰지 않는다 — 앱이 진짜 원인(SOFT · PIN · POWER)을 그대로 본다 (42).

| 경우 | 앱 `reset info` |
|---|---|
| `reset boot` → 부트로더(count 33) → `boot jump` | `RESET_BIT_JUMP`, count 33 (그대로) |
| `reset reset` | `RESET_BIT_SOFT` (42 와 같다) |
| `reset uf2` → TinyUF2 에 UF2 복사 → 리셋 | `RESET_BIT_SOFT` — TinyUF2 는 우리 원인 레지스터를 모른다. `reset uf2` 가 남긴 SOFT 가 남는다 |

## 4. 빌드 도구의 python

`flash-uf2` 첫 시도에서 터치가 조용히 빠지고 30 초 기다리다 끝났다. CMake 의 `find_package(Python3)` 가 homebrew python 3.12 를 골랐는데 거기에 pyserial 이 없었다(`/usr/bin/python3` 에는 있다). 43 의 `flash-cdc`(download.py)도 같은 python 으로 돌 뻔했다.

- CMake 에 `SERIAL_PYTHON` 을 두었다: `Python3_EXECUTABLE` 에 pyserial 이 없으면 PATH 의 `python3` · `/usr/bin/python3` 를 차례로 시험해 `import serial` 되는 것을 쓴다. 구성할 때 `-- python (serial tools): /usr/bin/python3` 로 찍는다.
- `mkuf2.py` · `download.py` 만 `SERIAL_PYTHON` 으로 돈다. `mkfwtag.py` 는 표준 라이브러리뿐이라 그대로.
- `mkuf2.py` 는 터치를 건너뛰면 까닭을 찍는다(`pyserial 이 없어 건너뛴다 (python 경로)` · `보드 포트가 없다`).

## 5. 확인 (보드)

| 시험 | 결과 |
|---|---|
| 앱 R19 를 `download.py` 로 (R18 위에) | 1.69 s, CRC `0x98D0` 같음 |
| 앱 `reset uf2` | XIAOC5BOOT 드라이브가 떴다 |
| 그 드라이브에 부트로더 R7 UF2 | 앱으로 다시 떴다, `reset boot` → `B261212R7` |
| 부트로더 `boot jump` | 앱 `RESET_BIT_JUMP`, count 그대로 |
| 앱 `flash-uf2` (드라이브 없음) | `touch : /dev/cu.usbmodem1412303 1200 bps → TinyUF2` → 드라이브 → 복사, **3 초**, 리셋 버튼 없이 |

## 남은 것

- **부트로더에서 `reset uf2` · 1200 bps 터치는 보드에서 시험하지 않았다.** 코드는 앱과 같다(같은 `reset.c` · `cdc.c`).
- TinyUF2 드라이브에서 아무것도 쓰지 않고 나오려면 리셋 버튼이 필요하다(TinyUF2 에 시간 초과가 없다).
- 리셋 버튼 두 번은 이제 보드가 USB 에 응답하지 않을 때만 쓴다. 그때도 안 되면 45 의 ROM DFU.

## 확인 필요

- [x] TinyUF2 더블탭 표시 값과, 앱에서 써서 UF2 드라이브로 들어가는지 — `0xF01669EF`, 들어간다 (24 에서 넘어온 것)
- [x] `boot jump` 로 넘어간 앱의 리셋 원인 — `RESET_BIT_JUMP`
- [ ] 부트로더에서 `reset uf2` · 1200 bps 터치
- [ ] Windows · Linux 에서 1200 bps 터치 (드라이버가 DTR 을 내리는지)

# 42. TAG 검증과 앱 점프

> 앱을 `0x0801_A000` 으로 옮기고, 바로 앞 페이지 `0x0801_8000` 에 TAG(`firm_tag_t`)를 둔다. 부트로더는 **USB 를 켜기 전에** TAG · 이미지 CRC-16 · `firm_ver_t` 를 검사하고, 맞으면 앱으로 점프한다. 앱의 `reset boot`(백업 레지스터 부팅 요청)나 앱이 없을 때만 머물러 USB · CLI 를 연다. 앱 UF2 는 TAG 와 앱을 함께 담아 `0x0801_8000` 부터 쓰므로 부트로더를 건드리지 않는다(앱 V261212R16 · 부트로더 B261212R5, 2026-12-12).
> 관련: [40](40-boot-architecture.md) 3 · 6 · 7절 설계 · [41](41-boot-skeleton.md) 부트로더 골격 · [02](02-memory-map.md) 파티션

---

## 1. 내장 플래시 배치

| 주소 | 크기 | 내용 | 누가 쓰나 |
|---|---|---|---|
| `0x0800_0000` | 32 KB | TinyUF2 | 쓰지 않는다 |
| `0x0800_8000` | 64 KB | 부트로더 `stm32c5-boot` | UF2 (`stm32c5-boot.uf2`) |
| `0x0801_8000` | 8 KB | **TAG** `firm_tag_t` | UF2 (`stm32c5-fw.uf2` 앞부분), 43 부터 부트로더 |
| `0x0801_A000` | 904 KB | **앱** — 벡터 1 KB · `+0x400` `firm_ver_t` · 코드 | UF2 (`stm32c5-fw.uf2`), 43 부터 부트로더 |

- 앱 링커: `VECTOR 0x0801_A000` · `VER 0x0801_A400` · `FLASH 0x0801_A800 ~ 0x080F_C000`. `_fw_flash_size = _fw_flash_end - _fw_flash_begin` 을 더했다. VTOR 은 `SystemInit` 이 벡터 테이블 심볼로 정하므로 고칠 것이 없었다.
- 내장 플래시 드라이버(앱 · 부트로더)가 **부트로더 영역 `0x0800_8000 ~ 0x0801_7FFF` 를 거부**한다. `flash info` 에 `protected … bootloader` 로 보인다.

## 2. TAG 와 앱 정보

```c
typedef struct
{
  uint32_t magic_number;      // "VER " 0x56455220
  char     version_str[32];
  char     name_str[32];
  uint32_t firm_addr;         // _fw_flash_begin = 0x0801_A000
  uint32_t firm_size;         // _fw_flash_size  (42 에서 더함)
} firm_ver_t;                 // 앱 +0x400 (.version)

typedef struct
{
  uint32_t magic_number;      // "TAG " 0x54414720
  uint32_t fw_addr;           // 앱 절대 주소 0x0801_A000
  uint32_t fw_size;           // = firm_ver_t.firm_size
  uint32_t fw_crc;            // 앱 fw_size 바이트의 CRC-16
  uint32_t tag_crc;           // 앞 16 바이트의 CRC-16
} firm_tag_t;                 // 0x0801_8000
```

- FRDM-IMXRT1186 과 같은 형식이다. 다른 점 둘: TAG 크기 4 KB → **8 KB**(내장 플래시 페이지), `fw_addr` 는 TAG 에서의 거리가 아니라 **앱 절대 주소**.
- CRC-16 은 `utilCalcCRC`(poly 0x8005, MSB first, 초기값 0) — PC 의 `crc16()` 과 같다.

### 만들기 — `tools/mkfwtag.py`

```bash
cmake --build build --target uf2        # stm32c5-fw/build
#   mkfwtag.py : stm32c5-fw.bin → stm32c5-fw-tag.bin (TAG 8 KB + 앱)
#   mkuf2.py   : stm32c5-fw-tag.bin → stm32c5-fw.uf2 (0x0801_8000 부터)
cmake --build build --target flash-uf2  # 리셋 두 번 → XIAOC5BOOT 에 복사
```

- `firm_ver_t` 가 없거나 `firm_addr` 가 `0x0801_A000` 이 아니면 멈춘다(링커 주소 실수를 빌드 때 잡는다).
- R16: `78,600 B`, CRC `0xCD60`, UF2 `0x0801_8000 ~ 0x0802_D308`. **TinyUF2 가 이 주소를 받아 주었다** (Seeed 설정의 앱 슬롯 488 KB 안).

## 3. 부트로더의 판정 — `ap/ap.c` 의 `bootUp()`

판정 순서는 `ap.c` 에서 읽는다. 검사 · 점프 · 옮기기 같은 수단은 `ap/modules/boot/boot.c` 에 있다.

| 순서 | 판정 | 결과 |
|---|---|---|
| ① | 백업 레지스터 `HW_RTC_BOOT_MODE` 의 `MODE_BIT_BOOT` (앱 `reset boot`) | 머문다 `stay (boot request)` |
| ② | TAG magic · `tag_crc` · `fw_addr` · `fw_size` 범위 → `firm_size == fw_size` → 이미지 CRC → `firm_addr` | 하나라도 틀리면 머문다 `stay (no valid app)` |
| ③ | 모두 맞음 | `bspJumpToAddr(0x0801_A000)` |

- **판정은 USB 를 켜기 전에 한다.** `hwInit` 에서 `usbInit` · `cdcInit` · `logOpen` 을 빼고 모듈 init 으로 옮겼다. `apInit` 이 `bootUp()` 을 `moduleInit()` 보다 먼저 부르므로, 점프하면 모듈 init(usb · log · cli)은 돌지 않고 PC 에는 부트로더가 한 번도 보이지 않는다(40 6절). 처음(42)에는 판정이 `boot` 모듈 init(HIGH)에 있었다. 찾기 어려워 13 7절 #26 에서 `ap.c` 로 옮겼다.
- 판정 시간 **12 ms** (78,600 B CRC-16, 144 MHz, 표 방식). 904 KB 꽉 차면 약 140 ms 로 본다.
- CLI: `boot info` (ver · tag · 판정), `boot jump` (USB 를 떼고 점프).
- 부팅 요청은 40 6절의 후보 2 **TAMP 백업 레지스터**로 정했다. 24 에서 TinyUF2 가 쓰지 않는 것을 확인했고, 앱에 이미 `resetToBoot()` 가 있었다. 44 에서 `reset uf2` · 1200 bps 터치와 함께 정리한다.

### 리셋 원인을 앱에 넘기기

41 에서 남긴 문제 — 부트로더와 앱이 둘 다 `resetInit()` 을 부르면 부트로더가 원인을 지워 앱이 못 본다.

- 부트로더의 `resetInit()` 은 **백업 레지스터를 읽기만** 한다.
- 머물 때만 `resetCommit()` 으로 앱의 `resetInit()` 과 같은 기록(원인 · 모드 지움, 횟수 + 1)을 한다.
- 그래서 앱 `reset reset` → 부트로더 통과 → 앱에서 `RESET_BIT_SOFT`, 리셋 버튼 → 앱에서 `RESET_BIT_PIN` 이 그대로 보인다.

## 4. 점프 — `bspDeInit` → `bspJumpToAddr` (부트로더 bsp)

47 에서 h5 처럼 정리(`bspDeInit`: 인터럽트 · ICACHE)와 점프(`bspJumpToAddr`: 스택 한계 · VTOR · MSP · PC)를 나눴다. `bootJumpFirm` 이 `usbDeInit` → `bspDeInit` → `bspJumpToAddr` 순서로 부른다.

| 할 일 | 이유 |
|---|---|
| `__disable_irq`, SysTick 끄기 · 대기 지우기, NVIC 전부 끄고 대기 지우기 | 앱이 VTOR 를 옮기기 전에 남은 인터럽트가 부트로더 핸들러로 가지 않게. PRIMASK 는 막은 채로 넘긴다 — 앱 `resetMain` 이 연다 |
| ICACHE 무효화 후 끄기 | 43 부터 부트로더가 앱을 방금 썼을 수 있다 |
| `MSPLIM` · `PSPLIM` · `CONTROL` = 0 | 부트로더 스택 한계가 남으면 앱 스택에서 폴트 |
| `VTOR` · `MSP` = 벡터[0] · `PC` = 벡터[1] | MSP 를 바꾼 뒤 스택을 쓰지 않도록 어셈블리로 |

- XSPI · 클럭은 되돌리지 않는다. 앱의 `qspiInit()` 이 `HAL_RCC_XSPI1_Reset()` 과 칩 리셋(0x66 · 0x99)부터 하고, `bspInit` 의 클럭 설정은 어느 상태에서 들어와도 HSIS 로 바꾼다(TinyUF2 에서 들어오는 것을 가정해 만들었다).
- `boot jump` 처럼 USB 를 연 뒤에 넘어갈 때는 `usbDeInit()` — `tud_disconnect` → 100 ms → USB 블록 리셋 · 클럭 끄기. PC 가 장치가 떨어진 것을 보고 앱으로 다시 붙는다.

앱의 `handoff` 로 본 부트로더가 넘긴 상태:

```
VTOR         : 0x0801A000
PRIMASK      : 1
SysTick CTRL : 0x00000000  LOAD 0
NVIC enabled :                       (없음)
RCC CR1      : 0x00030033  (HSIS 1 HSIDIV3 1 PSIS 0 HSE 1 HSERDY 1)
RCC CFGR1    : 0x00000009  (SYSCLK HSIS)
RCC APB2ENR  : 0x00000000  (USB 0)
ICACHE CR    : 0x00000004             (꺼짐)
```

## 5. 확인 (보드)

| 경우 | 결과 |
|---|---|
| 부트로더 B261212R4 만, TAG 자리는 옛 앱 찌꺼기 | `boot : app NONE (0 ms)` → `stay (no valid app)` → 그 뒤 `usbInit()`. `boot info` ver · tag 모두 none |
| 앱 UF2 (TAG + R16) 기록 | TinyUF2 → 부트로더 → **앱으로 점프**. 앱 `hwinfo` Addr `0x0801A000`, `flash info` 에 TinyUF2 · bootloader · running image `0x0801A000~0x0802DFFF` 보호 |
| 앱 `reset boot` | 부트로더 `RESET_BIT_SOFT` · `MODE_BIT_BOOT` → `app TAG (valid) (12 ms)` → `stay (boot request)`. `boot info` R16 · 78,600 B · CRC `0xCD60` |
| 부트로더 `boot jump` | USB 가 떨어졌다 앱으로 다시 붙음 (`XIAO-C5-FW`) |
| 앱 `reset reset` | 부트로더를 지나 앱까지 자동. 앱 `reset info` 에 `RESET_BIT_SOFT`, 횟수 + 1 |
| 부트로더 B261212R5 | 머무는 동안 LED 100 ms 토글 (사용자 요청) — 눈으로 확인 |

포트 이름(`/dev/cu.usbmodem1412301`)은 부트로더 · 앱 모두 같아 baram-term 이 매번 다시 붙었다.

## 6. 남은 것

- **`handoff.boot_count` 가 부팅마다 2 씩 오른다.** 부트로더와 앱이 같은 NO_INIT 주소(`0x2003_E000`)에 `handoff` 를 두고 둘 다 센다. 앱의 `handoff` 는 이제 TinyUF2 가 아니라 부트로더가 넘긴 상태다. 부팅 횟수는 `reset info` 의 count(백업 레지스터)를 본다.
- ~~`boot jump` 로 넘어가면 앱에는 원인이 `RESET_BIT_PIN` 으로 보인다~~ — 44 에서 `RESET_BIT_JUMP` 를 더했다 ([44](44-boot-entry.md) 3절).
- 앱이 커져 `0x0808_2000`(TinyUF2 앱 슬롯 끝으로 보이는 곳)을 넘으면 UF2 로 못 쓸 수 있다 — 그때는 43 의 USB 다운로드를 쓴다.
- 부팅 요청 방식 정리(`reset uf2`, 1200 bps 터치)는 44.

## 확인 필요

- [x] TinyUF2 가 `0x0801_8000` 뒤 주소를 받아 주는지 — 받는다 (`0x0802_D308` 까지)
- [x] 부트로더가 앱 원인 · 횟수를 지우지 않고 넘기는지 — 읽기만 하고 머물 때만 기록
- [ ] TinyUF2 가 받아 주는 주소의 끝 (488 KB 슬롯 `0x0808_2000` 인지) — 앱이 커지면, 또는 43
- [ ] 904 KB 꽉 찬 앱의 판정 시간 (약 140 ms 예상)

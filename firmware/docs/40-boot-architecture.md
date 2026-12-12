# 40. 부트 구조 — TinyUF2 뒤에 우리 부트로더를 두기 (설계)

> TinyUF2 는 그대로 두고, 그 앱 자리(`0x0800_8000`)에 우리 부트로더 `stm32c5-boot` 를 둔다. 앱은 그 뒤 `0x0801_A000` 에 둔다. 이 문서는 파티션, TAG 형식, 머무는 조건, 점프 절차, 업데이트 흐름을 정한다. **이 문서는 설계다.** 41(골격) · 42(TAG 검증 · 점프) · 43(USB CDC 다운로드) · 44(진입 경로)에서 구현하며 확인한다.
> 관련: [02-memory-map.md](02-memory-map.md) · [03-boot-chain.md](03-boot-chain.md) · [12-project-skeleton.md](12-project-skeleton.md)
>
> 출처: FRDM-IMXRT1186 `docs/40-boot-architecture.md` · `42-app-jump.md` · `43-uart-download.md`, NUCLEO-N657X0 부트로더 구조.

---

## 1. 무엇을 정하나

| 항목 | 정한 것 | 근거 |
|---|---|---|
| TinyUF2 | **그대로 둔다.** 우리 부트로더가 망가졌을 때의 복구 길이다 | 디버거가 없다 ([03](03-boot-chain.md) 3절) |
| 부트로더 위치 | `0x0800_8000`, 64 KB. **UF2 로 설치**한다 | TinyUF2 가 점프하는 자리 |
| 부트로더 업데이트 | **UF2 로만** (리셋 두 번 → 드라이브에 복사). 자기 자신을 USB CDC 로 고쳐 쓰지 않는다 | 고쳐 쓰다 끊기면 복구 길이 TinyUF2 뿐이다. 그 길이 이미 가장 쉽다 |
| 부트로더 구성 | **RTOS 없음.** led · usb(cdc) · cli · log · flash · reset · cmd | FRDM · N657X0 와 같다. 작고 단순하게 |
| 앱 위치 | `0x0801_A000` (TAG 는 바로 앞 페이지 `0x0801_8000`) | [02](02-memory-map.md) 2절 |
| 앱 업데이트 | 부트로더가 **USB CDC** 로 받는다 (`download.py`) | 앱이 돌고 있어도 명령 하나로 |
| TAG | `firm_tag_t` (FRDM 과 같다), CRC-16 | `download.py` · `mkfwtag.py` 를 FRDM 에서 가져온다 |
| 앱 정보 | 앱 이미지 `+0x400` 에 `firm_ver_t` | NUCLEO 링커가 이미 `VECTOR 1 KB` · `VER 1 KB` 로 나눠 두었다 |

## 2. 파티션 (확정 후보)

[02](02-memory-map.md) 2절의 표와 같다.

| 주소 | 크기 | 내용 |
|---|---|---|
| `0x0800_0000` | 32 KB | TinyUF2 — 쓰지 않는다 |
| `0x0800_8000` | 64 KB | 부트로더 |
| `0x0801_8000` | 8 KB | TAG |
| `0x0801_A000` | 904 KB | 앱 (벡터 · `+0x400` `firm_ver_t` · 코드) |
| `0x080F_C000` | 16 KB | 저장 (앱 전용) |

**부트로더가 쓸 수 있는 범위는 `0x0801_8000` ~ `0x080F_BFFF` 뿐이다.** 다운로드 명령의 주소가 이 밖이면 거부한다. 자기 자신과 TinyUF2 를 지울 수 없게 코드로 막는다.

## 3. TAG 와 앱 정보

FRDM-IMXRT1186 42 와 같은 형식을 쓴다.

```c
typedef struct
{
  uint32_t magic_number;      // "VER " 0x56455220
  char     version_str[32];
  char     name_str[32];
  uint32_t firm_addr;         // 링커 심볼 _fw_flash_begin = 0x0801_A000
  uint32_t firm_size;         // 링커 심볼 _fw_flash_size
} firm_ver_t;                 // 앱 이미지 +0x400

typedef struct
{
  uint32_t magic_number;      // "TAG " 0x54414720
  uint32_t fw_addr;
  uint32_t fw_size;
  uint32_t fw_crc;            // 앱 이미지 fw_size 바이트의 CRC-16
  ...
} firm_tag_t;                 // 0x0801_8000
```

- 판정 순서: TAG magic · tag_crc → `firm_size == fw_size` (옛 TAG 거르기) → 이미지 CRC-16 → `firm_ver_t.firm_addr == 0x0801_A000`.
- CRC 는 `utilCalcCRC`(poly 0x8005, MSB first, 초기값 0). PC 쪽 `crc16()` 과 같다.
- 정확한 필드는 42 에서 FRDM 코드를 가져오며 이 문서에 맞춘다.

## 4. 부트로더에 머무는 조건

판정은 `apInit()` 에서 USB · CLI 를 열기 **전에** 한다. 앱으로 갈 때는 USB 를 열지 않는다. USB 를 열었다 닫으면 PC 에 장치가 한 번 붙었다 떨어져 보인다.

| 순서 | 판정 | 결과 |
|---|---|---|
| ① | 앱이 남긴 **부팅 요청** (`reset boot` · cmd `FW_UPDATE`) | 머문다 (boot request) |
| ② | TAG · CRC · `firm_ver_t` 판정 실패 | 머문다 (no valid app) |
| | 모두 통과 | 앱으로 점프 |

- **부팅 요청을 어디에 남기나**가 이 설계의 가장 큰 미정이다. 앱 → 리셋 → **TinyUF2** → 부트로더 순서라서, 그 사이 TinyUF2 가 RAM 을 덮을 수 있다. 20 에서 TinyUF2 가 덮는 RAM 범위를 재고 정한다. 후보는 셋이다.
  1. TinyUF2 가 건드리지 않는 RAM `NO_INIT`
  2. TAMP 백업 레지스터 (리셋에도 남는다. TinyUF2 가 쓰지 않는다면)
  3. 리셋하지 않고 앱이 부트로더로 바로 점프 (상태를 정리하기 어려워 마지막 수단)
- BOOT 버튼은 쓸 수 없다. 리셋 때 누르면 ROM 으로 간다([03](03-boot-chain.md) 2절).
- LED 약속: 부트로더는 짧게 두 번씩 깜박, 앱은 1 초 주기. 오류는 빠른 깜박. (LED 가 하나뿐이라 무늬로 나눈다.)

## 5. 앱으로 넘어가는 절차 (`bspJumpToApp`)

| 할 일 | 이유 |
|---|---|
| USB 를 열었다면 닫고 USB 주변장치를 리셋 | 앱이 TinyUSB 를 처음부터 연다. 열린 채 넘기면 앱 초기화와 부딪힌다 |
| SysTick 끄기, NVIC 전부 끄고 대기 지우기 | 앱이 VTOR 를 옮기기 전에 남은 인터럽트가 뜨면 부트로더 핸들러로 간다 |
| 클럭을 리셋 상태로 되돌릴지 정한다 | 앱의 `SystemInit` · 클럭 코드가 리셋 상태를 가정하면 틀린다. 20 에서 TinyUF2 가 넘겨준 상태를 보고 같은 규칙을 정한다 |
| 명령 캐시(ICACHE) 무효화 | 부트로더가 방금 앱을 썼다. 캐시에 옛 내용이 있을 수 있다 |
| `MSPLIM = 0` | 부트로더 스택 하한이 남아 있으면 앱 스택에서 바로 폴트 (N657X0 와 같은 함정) |
| `VTOR = 0x0801_A000`, `MSP = 벡터[0]`, `PC = 벡터[1]` | |

TinyUF2 → 부트로더 점프에도 같은 문제가 있다. 부트로더는 TinyUF2 가 남긴 상태를 가정하지 않고 자기가 쓸 것을 처음부터 설정한다.

## 6. 업데이트 흐름 (43)

| 순서 | PC (`download.py`) | 보드 |
|---|---|---|
| 1 | 앱 포트에 cmd `FW_UPDATE` | 앱이 부팅 요청을 남기고 리셋 |
| 2 | 포트가 사라졌다 다시 나타나기를 기다린다 | TinyUF2 를 지나 부트로더가 머문다. USB CDC 를 연다 |
| 3 | 부트로더 포트에 지우기 · 쓰기 (`0x0801_A000` ~) | 범위 밖 주소는 거부 |
| 4 | TAG 쓰기 (맨 마지막) | TAG · CRC 를 다시 판정 |
| 5 | cmd `FW_JUMP` | 앱으로 점프 |

- 리셋하면 USB 가 끊겼다 다시 붙는다. `download.py` 는 같은 장치가 다시 나타날 때까지 기다렸다가 포트를 다시 연다. 앱과 부트로더는 USB 제품 문자열로 구분한다(`... boot` / `... fw`).
- **TAG 는 맨 마지막에 쓴다.** 도중에 끊기면 TAG 가 틀려서 다음 부팅에 부트로더가 머문다.
- 부트로더(뱅크 1)가 뱅크 1 의 앱 페이지를 지우는 동안 CPU 가 멈춘다. USB 가 그 사이 응답을 못 해도 PC 가 다시 시도하는지, 지우기를 페이지 하나씩 나눠야 하는지 25 · 43 에서 잰다.

## 7. 앱에서 바뀌는 것 (42)

| 바뀌는 것 | 내용 |
|---|---|
| 링커 | `VECTOR` 시작 `0x0801_A000`, `VER` `0x0801_A400` |
| `system_stm32c5xx.c` | VTOR = `0x0801_A000` |
| `firm_ver_t` | `hw.c` 의 `.version` 섹션 |
| 빌드 산출물 | `.bin` (다운로드용, TAG 없음), `-tag.uf2` (TAG + 앱, UF2 로 한 번에 쓸 때) |

## 확인 필요

- [ ] 부팅 요청을 남길 곳 (4절 후보 셋) — 20 에서 RAM 범위를 재고 41 · 44 에서 정한다
- [ ] TinyUF2 가 넘겨줄 때의 클럭 · USB 상태 — 20
- [ ] USB VID/PID 를 무엇으로 할지 — Seeed 의 `0x2886` 을 그대로 쓸지, 시험용 PID 를 쓸지 (공개 배포 전에는 정해야 한다)
- [ ] 같은 뱅크 지우기 중 USB 응답 — 25 · 43
- [ ] 앱에서 TinyUF2 로 바로 들어가는 방법 (`reset uf2`) — TinyUF2 의 더블탭 표시 위치를 알아야 한다. 44
